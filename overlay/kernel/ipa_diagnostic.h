// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ipa_perf_guest.h"
#include <cerrno>

namespace idroid::threads {
uint32_t current_qos_state();
int reconcile_pcm_writer_nice();
}

namespace idroid::diagnostic {
// Local descriptor map. A binding is valid only in the image which opened it.
// Untracked descriptor transfer/fork/exec is deliberately unknown.
constexpr unsigned kAudioFds = 4096, kAudioEndpoints = 8;
inline uint64_t bindings[kAudioFds]{}, epochs[kAudioFds]{};
inline uint64_t speaker_epoch(int fd) {
  return fd >= 0 && static_cast<unsigned>(fd) < kAudioFds ?
      __atomic_load_n(&epochs[fd], __ATOMIC_ACQUIRE) : 0;
}
struct Speaker {
  uint64_t generation, image, busy, last, next, next_policy, attempted, accepted, calls,
      errors, short_writes, unknown, suppressed, header, thread;
};
inline Speaker speakers[kAudioEndpoints]{};
inline uint64_t speaker_generation(int fd) {
  if (!performance::ring || fd < 0 || static_cast<unsigned>(fd) >= kAudioFds) return 0;
  auto gen = __atomic_load_n(&bindings[fd], __ATOMIC_ACQUIRE);
  if (!gen) return 0;
  auto& s = speakers[gen % kAudioEndpoints];
  return __atomic_load_n(&s.generation, __ATOMIC_ACQUIRE) == gen &&
         __atomic_load_n(&s.image, __ATOMIC_RELAXED) == performance::image ? gen : 0;
}
inline uint64_t speaker_open(int fd) {
  if (!performance::ring || fd < 0 || static_cast<unsigned>(fd) >= kAudioFds) return 0;
  uint64_t gen = ipa_perf_producer(performance::ring);
  auto& s = speakers[gen % kAudioEndpoints];
  if (__atomic_exchange_n(&s.busy, 1, __ATOMIC_ACQUIRE)) return 0;
  __atomic_store_n(&s.generation, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&s.image, performance::image, __ATOMIC_RELAXED);
  s.last = s.next = s.next_policy = s.attempted = s.accepted = s.calls = s.errors = s.short_writes =
      s.unknown = s.suppressed = s.header = s.thread = 0;
  __atomic_store_n(&s.generation, gen, __ATOMIC_RELEASE);
  __atomic_store_n(&bindings[fd], gen, __ATOMIC_RELEASE);
  __atomic_add_fetch(&epochs[fd], 1, __ATOMIC_RELEASE);
  __atomic_store_n(&s.busy, 0, __ATOMIC_RELEASE);
  ipa_perf_mark(performance::ring, IPA_GUEST, 100, gen, performance::process, performance::image, 1);
  return gen;
}
inline void speaker_forget(int fd) {
  if (performance::ring && fd >= 0 && static_cast<unsigned>(fd) < kAudioFds) {
    __atomic_store_n(&bindings[fd], 0, __ATOMIC_RELEASE);
    __atomic_add_fetch(&epochs[fd], 1, __ATOMIC_RELEASE);
  }
}
inline void speaker_dup(int from, int to) {
  if (!performance::ring || from == to || to < 0 || static_cast<unsigned>(to) >= kAudioFds) return;
  __atomic_store_n(&bindings[to], speaker_generation(from), __ATOMIC_RELEASE);
  __atomic_add_fetch(&epochs[to], 1, __ATOMIC_RELEASE);
}
inline void speaker_totals(Speaker& s, uint64_t gen, uint64_t now) {
  ipa_perf_write(performance::ring, IPA_GUEST, 101, now, now, gen, s.attempted, s.accepted, s.calls);
  ipa_perf_write(performance::ring, IPA_GUEST, 102, now, now, gen, s.errors, s.short_writes, s.unknown);
  ipa_perf_write(performance::ring, IPA_GUEST, 117, now, now, gen, s.suppressed, s.header, s.thread);
}
// No PCM reads, no waits, no fd syscalls. Unknown vector length cannot establish a deficit.
inline void speaker_write(int fd, uint64_t gen, uint64_t epoch, uint64_t bytes, ssize_t result, int error, bool known) {
  if (!gen) return;
  auto& s = speakers[gen % kAudioEndpoints];
  if (__atomic_exchange_n(&s.busy, 1, __ATOMIC_ACQUIRE)) {
    __atomic_add_fetch(&performance::ring->lost[IPA_GUEST], 1, __ATOMIC_RELAXED);
    return;
  }
  if (speaker_generation(fd) != gen || speaker_epoch(fd) != epoch) {
    __atomic_add_fetch(&performance::ring->lost[IPA_GUEST], 1, __ATOMIC_RELAXED);
  } else {
    const auto now = ipa_perf_now();
    const auto alias = performance::thread_alias();
    const bool writer_changed = alias != s.thread;
    if (writer_changed) s.thread = alias;
    // First successful record is the format header; reject unknown formats from accounting.
    if (!s.header) {
      if (known && bytes == 16 && result == 16) s.header = 1;
      else {
        ++s.unknown;
        if (result > 0) s.header = 2;
      }
    } else if (s.header == 1) {
      // Publish only the PCM writer, not the format-opening thread. Refresh
      // at the existing interval boundary, and immediately on handoff.
      if (writer_changed || s.calls == 0)
        ipa_perf_mark(performance::ring, IPA_GUEST, 112, gen, performance::process, alias, performance::image);
      if (writer_changed || s.calls == 0 || now >= s.next)
        ipa_perf_writer_publish(performance::ring, gen, performance::process,
            performance::image, alias, performance::sampler_thread, now);
      ++s.calls;
      if (known) s.attempted += bytes; else ++s.unknown;
      if (result > 0) s.accepted += static_cast<uint64_t>(result);
      if (result < 0) ++s.errors;
      if (known && result >= 0 && static_cast<uint64_t>(result) < bytes) ++s.short_writes;
      if (result < 0 || (known && result >= 0 && static_cast<uint64_t>(result) < bytes) ||
          (s.last && now - s.last >= 20000000ull)) {
        if (ipa_perf_admit(performance::ring, 33, now, 8))
          ipa_perf_write(performance::ring, IPA_GUEST, 103, s.last ? s.last : now, now, gen, bytes,
                         result < 0 ? 0 : result, result < 0 ? static_cast<uint64_t>(error == EAGAIN ? 1 : error == EINTR ? 2 : 3) : 0);
        else ++s.suppressed;
      }
      s.last = now;
    } else ++s.unknown;
    if (s.header == 1 && s.calls > 0 && now >= s.next_policy) {
      // Exactly one active PCM writer, not the header-opening thread or the
      // Android AudioTrack consumer. At most one bounded policy attempt / 10 s.
      // The observed host policy is independently sampled from /proc.
      const uint32_t requested = threads::current_qos_state();
      const int result = requested == UINT32_MAX ? 4 : threads::reconcile_pcm_writer_nice();
      ipa_perf_mark(performance::ring, IPA_GUEST, 126, gen, alias, requested, result);
      s.next_policy = now + 10000000000ull;
    }
    if (now >= s.next) {
      speaker_totals(s, gen, now);
      s.next = now + 1000000000ull;
    }
  }
  __atomic_store_n(&s.busy, 0, __ATOMIC_RELEASE);
}
inline thread_local uint64_t ipc_operation = 0;
// A parent trap token spans split mach_msg2 calls. Record outcomes, not message contents.
struct IpcOperation {
  uint64_t prior = 0, id = 0, start = 0, owner = 0, image = 0, kind = 0;
  explicit IpcOperation(uint64_t options) {
    if (!performance::ring || !performance::wait_role || !(options & 3)) return;
    prior = ipc_operation;
    start = ipa_perf_now();
    if (!ipa_perf_admit(performance::ring, performance::wait_role == 7 ? 37 : 34, start,
                        performance::wait_role == 7 ? 4 : 16)) { start = 0; return; }
    owner = performance::process;
    image = performance::image;
    kind = options & 3;
    id = ipc_operation = ipa_perf_producer(performance::ring);
    ipa_perf_write(performance::ring, IPA_GUEST, 104, start, start, owner, id, image, kind);
    ipa_perf_write(performance::ring, IPA_GUEST, 113, start, start, owner, id, performance::thread_alias(), image);
  }
  void finish(uint64_t result) {
    if (!id) return;
    if (owner == performance::process && image == performance::image)
      ipa_perf_write(performance::ring, IPA_GUEST, 105, start, ipa_perf_now(), owner, id, kind,
                     result == 0 ? 0 : result == 0x10004003 || result == 0x10000004 ? 1 :
                     result == 0x10004005 || result == 0x10000007 ? 2 : 3);
    ipc_operation = prior;
    id = 0;
  }
  ~IpcOperation() { if (id) finish(UINT64_MAX); }
};
template<class Call>
inline uint64_t ipc_phase(uint64_t options, Call call) {
  if (!performance::ring || !ipc_operation) return call();
  const uint64_t begin = ipa_perf_now(), parent = ipc_operation;
  const uint64_t result = call();
  if (parent == ipc_operation)
    ipa_perf_write(performance::ring, IPA_GUEST, 114, begin, ipa_perf_now(), performance::process,
                   parent, options & 3, result == 0 ? 0 : result == 0x10004003 || result == 0x10000004 ? 1 :
                   result == 0x10004005 || result == 0x10000007 ? 2 : 3);
  return result;
}
}
