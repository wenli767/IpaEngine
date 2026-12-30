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

// Functional PCM policy correction is independent of optional performance logs.
// Only audio_open registers this FD. Token and PID checks disallow stale,
// reused, duplicated-overwritten, and fork-inherited unrelated descriptors.
inline uint64_t pcm_fd_token[kAudioFds]{};
inline uint32_t pcm_fd_owner[kAudioFds]{};
inline uint64_t pcm_sequence = 0, pcm_active_token = 0;
inline uint32_t pcm_header_state = 0; // 0 pending, 1 valid, 2 malformed

inline void pcm_open(int fd) {
  if (fd < 0 || static_cast<unsigned>(fd) >= kAudioFds) return;
  const uint64_t token = __atomic_add_fetch(&pcm_sequence, 1, __ATOMIC_RELAXED);
  __atomic_store_n(&pcm_header_state, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&pcm_active_token, token, __ATOMIC_RELEASE);
  __atomic_store_n(&pcm_fd_owner[fd], static_cast<uint32_t>(getpid()), __ATOMIC_RELEASE);
  __atomic_store_n(&pcm_fd_token[fd], token, __ATOMIC_RELEASE);
}

inline bool pcm_marked(int fd) {
  if (fd < 0 || static_cast<unsigned>(fd) >= kAudioFds ||
      __atomic_load_n(&pcm_fd_owner[fd], __ATOMIC_ACQUIRE) != static_cast<uint32_t>(getpid()))
    return false;
  const uint64_t token = __atomic_load_n(&pcm_fd_token[fd], __ATOMIC_ACQUIRE);
  return token && token == __atomic_load_n(&pcm_active_token, __ATOMIC_ACQUIRE);
}

inline void pcm_forget(int fd) {
  if (fd < 0 || static_cast<unsigned>(fd) >= kAudioFds) return;
  __atomic_store_n(&pcm_fd_token[fd], 0, __ATOMIC_RELEASE);
  __atomic_store_n(&pcm_fd_owner[fd], 0, __ATOMIC_RELEASE);
}
inline void pcm_dup(int from, int to) {
  if (from == to || to < 0 || static_cast<unsigned>(to) >= kAudioFds) return;
  uint64_t token = 0;
  if (from >= 0 && static_cast<unsigned>(from) < kAudioFds &&
      __atomic_load_n(&pcm_fd_owner[from], __ATOMIC_ACQUIRE) == static_cast<uint32_t>(getpid()))
    token = __atomic_load_n(&pcm_fd_token[from], __ATOMIC_ACQUIRE);
  __atomic_store_n(&pcm_fd_owner[to], token ? static_cast<uint32_t>(getpid()) : 0, __ATOMIC_RELEASE);
  __atomic_store_n(&pcm_fd_token[to], token, __ATOMIC_RELEASE);
}

struct PcmWriterPolicy {
  uint64_t token = 0, next_check = 0;
  unsigned since_check = 0;
};
inline thread_local PcmWriterPolicy pcm_writer_policy{};
// Guest exec may close or reuse CLOEXEC descriptors without B_close.
// Retire the whole generation in O(1); older markers cannot become active
// again if a future image opens another speaker socket.
inline void pcm_reset_for_exec() {
  __atomic_store_n(&pcm_active_token, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&pcm_header_state, 0, __ATOMIC_RELEASE);
  pcm_writer_policy = {};
}

inline uint64_t speaker_generation(int fd);

// Called for the guest's actual PCM writes with or without logging. No PCM
// reads, no additional threads, no /proc sampling, no host playback changes.
// Only the first successful 16-byte format header enables follow-on correction.
inline void pcm_written(int fd, uint64_t bytes, ssize_t result) {
  if (fd < 0 || static_cast<unsigned>(fd) >= kAudioFds ||
      __atomic_load_n(&pcm_fd_owner[fd], __ATOMIC_ACQUIRE) != static_cast<uint32_t>(getpid()))
    return;
  const uint64_t token = __atomic_load_n(&pcm_fd_token[fd], __ATOMIC_ACQUIRE);
  if (!token || __atomic_load_n(&pcm_active_token, __ATOMIC_ACQUIRE) != token) return;
  const uint32_t header = __atomic_load_n(&pcm_header_state, __ATOMIC_ACQUIRE);
  if (header == 0) {
    if (bytes == 16 && result == 16)
      __atomic_store_n(&pcm_header_state, 1, __ATOMIC_RELEASE);
    else if (result > 0)
      __atomic_store_n(&pcm_header_state, 2, __ATOMIC_RELEASE);
    return;
  }
  if (header != 1 || !bytes || result <= 0) return;
  auto& writer = pcm_writer_policy;
  if (writer.token != token) {
    writer.token = token;
    writer.next_check = 0;
    writer.since_check = 63; // immediate first check, then every 64 writes
  }
  if (++writer.since_check < 64) return;
  writer.since_check = 0;
  const uint64_t now = ipa_perf_now();
  if (now < writer.next_check) return;
  const uint32_t requested = threads::current_qos_state();
  const int action = requested == UINT32_MAX ? 4 : threads::reconcile_pcm_writer_nice();
  // Correction is functional; the observation is optional and bounded.
  if (performance::ring) {
    const uint64_t gen = speaker_generation(fd);
    if (gen) ipa_perf_mark(performance::ring, IPA_GUEST, 126, gen,
                           performance::thread_alias(), requested, action);
  }
  writer.next_check = now + 10000000000ull;
}
inline uint64_t speaker_epoch(int fd) {
  return fd >= 0 && static_cast<unsigned>(fd) < kAudioFds ?
      __atomic_load_n(&epochs[fd], __ATOMIC_ACQUIRE) : 0;
}
struct Speaker {
  uint64_t generation, image, busy, last, next, attempted, accepted, calls,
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
  pcm_open(fd);
  if (!performance::ring || fd < 0 || static_cast<unsigned>(fd) >= kAudioFds) return 0;
  uint64_t gen = ipa_perf_producer(performance::ring);
  auto& s = speakers[gen % kAudioEndpoints];
  if (__atomic_exchange_n(&s.busy, 1, __ATOMIC_ACQUIRE)) return 0;
  __atomic_store_n(&s.generation, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&s.image, performance::image, __ATOMIC_RELAXED);
  s.last = s.next = s.attempted = s.accepted = s.calls = s.errors = s.short_writes =
      s.unknown = s.suppressed = s.header = s.thread = 0;
  __atomic_store_n(&s.generation, gen, __ATOMIC_RELEASE);
  __atomic_store_n(&bindings[fd], gen, __ATOMIC_RELEASE);
  __atomic_add_fetch(&epochs[fd], 1, __ATOMIC_RELEASE);
  __atomic_store_n(&s.busy, 0, __ATOMIC_RELEASE);
  ipa_perf_mark(performance::ring, IPA_GUEST, 100, gen, performance::process, performance::image, 1);
  return gen;
}
inline void speaker_forget(int fd) {
  pcm_forget(fd);
  if (performance::ring && fd >= 0 && static_cast<unsigned>(fd) < kAudioFds) {
    __atomic_store_n(&bindings[fd], 0, __ATOMIC_RELEASE);
    __atomic_add_fetch(&epochs[fd], 1, __ATOMIC_RELEASE);
  }
}
inline void speaker_dup(int from, int to) {
  pcm_dup(from, to);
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
