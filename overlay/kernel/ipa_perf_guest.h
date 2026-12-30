// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ipa_perf.h"

#include <cstring>

namespace idroid::performance {
inline ipa_perf_header* ring = nullptr;
// Updated only in startup, the surviving thread after fork, or successful exec.
inline uint64_t process = 0, image = 0;
inline const char* foreground = nullptr;
inline thread_local uint32_t sample_count[16] = {};
inline struct ipa_perf_aggregate summaries[16] = {};
inline uint64_t selected = 0;
inline uint64_t wait_role = 0;
inline thread_local uint64_t wait_thread = 0, sampler_thread = 0;
inline void register_thread() {
  if (ring && wait_role) sampler_thread = ipa_perf_process(ring, gettid());
}
inline uint64_t thread_alias() {
  if (!wait_thread) {
    wait_thread = ipa_perf_producer(ring);
    if (sampler_thread)
      ipa_perf_mark(ring, IPA_IDENTITY, 111, process, wait_thread, sampler_thread, image);
  }
  return wait_thread;
}
// Sample only the selected app and WebKit children. Randomized per-thread spacing
// avoids repeatedly sampling the same position in a periodic instruction loop.
inline bool isa_enabled = false;
inline thread_local uint32_t isa_until = 4096;
inline thread_local uint32_t isa_rng = 0;
inline thread_local bool main_thread = false;
inline thread_local uint32_t main_traps = 0;

struct MainCpuBucket {
  uint64_t busy, first, last, count, cpu_ns;
};
inline thread_local MainCpuBucket main_cpu[21] = {};

inline void main_cpu_span(uint64_t category, uint64_t start, uint64_t end, uint64_t cpu_start) {
  const uint64_t cpu_end = ipa_perf_clock(CLOCK_THREAD_CPUTIME_ID);
  if (!cpu_end || cpu_end < cpu_start || end < start) return;
  const uint64_t cpu = cpu_end - cpu_start;
  // A nested signal may only drop a sample, never reenter this bucket or wait.
  auto& b = main_cpu[category];
  if (__atomic_exchange_n(&b.busy, 1, __ATOMIC_ACQUIRE)) return;
  if (b.count && start >= b.first && start - b.first >= 1000000000ull) {
    ipa_perf_write(ring, IPA_GUEST, 52, b.first, b.last, process, category, b.count, b.cpu_ns);
    b.count = b.cpu_ns = 0;
  }
  if (!b.count) b.first = start;
  b.last = end;
  ++b.count;
  b.cpu_ns += cpu;
  __atomic_store_n(&b.busy, 0, __ATOMIC_RELEASE);
  if (category != 20 && end - start >= 16666667 && ipa_perf_admit(ring, 32, end, 8))
    ipa_perf_write(ring, IPA_INCIDENT, 53, start, end, process, category, cpu, image);
}

// Sample every 256th non-fast-path trap on the selected app's leader. The
// compatibility and wait samples underneath this category can overlap it.
struct MainTrapCpu {
  uint64_t started = 0, cpu = 0, owner = 0, exec = 0;
  MainTrapCpu() {
    if (!ring || !selected || !main_thread || (++main_traps & 255)) return;
    owner = process;
    exec = image;
    started = ipa_perf_now();
    cpu = ipa_perf_clock(CLOCK_THREAD_CPUTIME_ID);
  }
  ~MainTrapCpu() {
    if (started && cpu && process == owner && image == exec)
      main_cpu_span(20, started, ipa_perf_now(), cpu);
  }
};


inline void mark(uint64_t kind, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0) {
  ipa_perf_mark(ring, IPA_GUEST, kind, process, a, b, c);
}

inline void forked() {
  if (!ring) return;
  process = ipa_perf_process(ring, getpid());
  image = ipa_perf_producer(ring);
  for (auto& count : sample_count) count = 0;
  for (auto& stats : summaries) stats = {};
  selected = wait_role = wait_thread = 0;
  sampler_thread = process;
  isa_enabled = false;
  isa_until = 4096;
  isa_rng = 0;
  main_thread = false;
  main_traps = 0;
  for (auto& bucket : main_cpu) bucket = {};
  mark(40, image);
}

inline void init() {
  ring = ipa_perf_environment();
  if (!ring) return;
  foreground = getenv("IPA_PERF_APP");
  forked();
}

inline void exec(const char* path) {
  if (!ring) return;
  ipa_perf_writer_retire(ring, process, image);
  image = ipa_perf_producer(ring);
  for (auto& stats : summaries) stats = {};
  uint64_t role = 0;
  const char* name = strrchr(path, '/');
  name = name ? name + 1 : path;
  if (foreground && strcmp(path, foreground) == 0) role = 1;
  else if (strcmp(name, "MTLCompilerService") == 0 && strstr(path, "/System/Library/")) role = 7;
  else if (strcmp(name, "AudioConverterHighCapacityService") == 0 && strstr(path, "/System/Library/")) role = 8;
  else if (strcmp(name, "audiomxd") == 0 && strcmp(path, "/usr/libexec/audiomxd") == 0) role = 9;
  else if (strstr(path, "/WebKit") || strncmp(name, "com.apple.WebKit.", 17) == 0) role = 5;
  else if (strcmp(name, "backboardd") == 0 || strcmp(name, "SpringBoard") == 0 ||
           strcmp(name, "IPABoard") == 0 || strcmp(name, "ipa-board") == 0) role = 6;
  else if (strstr(path, "/containers/Bundle/Application/")) role = 2;
  selected = role == 1;
  wait_role = (role == 1 || role == 5 || role == 6 || role == 7 || role == 8 || role == 9) ? role : 0;
  wait_thread = 0;
  sampler_thread = gettid() == getpid() ? process : 0;
  isa_enabled = role == 1 || role == 5;
  isa_until = 4096;
  isa_rng = 0;
  main_thread = selected && gettid() == getpid();
  main_traps = 0;
  for (auto& bucket : main_cpu) bucket = {};
  mark(41, image, role);
  if (role == 5) {
    uint64_t subtype = strcmp(name, "com.apple.WebKit.WebContent") == 0 ? 1 :
                       strcmp(name, "com.apple.WebKit.GPU") == 0 ? 2 :
                       strcmp(name, "com.apple.WebKit.Networking") == 0 ? 3 : 0;
    mark(108, image, subtype);
  }
}

// One sampled compatibility attempt, mean interval 4096 traps per thread.
// event 92: source=process, a=original PC, b=instruction word + leader bit 32,
// c=thread CPU nanoseconds (-1 if unavailable). No register values or memory dumps.
// The interval excludes kernel signal delivery/return and the initial instruction fetch.
struct IsaSample {
  uint64_t started = 0, cpu = 0, owner = 0, exec_id = 0, pc = 0, opcode = 0;
  IsaSample(uint64_t address, uint32_t word) {
    if (!ring || !isa_enabled || !process || --isa_until) return;
    if (!isa_rng) isa_rng = static_cast<uint32_t>(ipa_perf_now()) ^ static_cast<uint32_t>(gettid());
    if (!isa_rng) isa_rng = 1;
    isa_rng ^= isa_rng << 13;
    isa_rng ^= isa_rng >> 17;
    isa_rng ^= isa_rng << 5;
    isa_until = 2048 + (isa_rng & 4095);
    owner = process;
    exec_id = image;
    pc = address;
    opcode = word | (gettid() == getpid() ? 1ull << 32 : 0);
    started = ipa_perf_now();
    cpu = ipa_perf_clock(CLOCK_THREAD_CPUTIME_ID);
  }
  ~IsaSample() {
    if (!started || process != owner || image != exec_id) return;
    const uint64_t end_cpu = ipa_perf_clock(CLOCK_THREAD_CPUTIME_ID);
    const uint64_t ended = ipa_perf_now();
    if (ended < started) return;
    ipa_perf_write(ring, IPA_GUEST, 92, started, ended, owner, pc, opcode,
                   cpu && end_cpu >= cpu ? end_cpu - cpu : UINT64_MAX);
  }
};

// Only preallocated memory, lock-free atomics and the async-signal-safe monotonic clock.
// A duration's start and end are matched by its sampled operation ID.
struct Wait {
  uint64_t started = 0, operation = 0, owner = 0, exec = 0, category = 0, kind = 0;
  unsigned slot = 0;
  uint64_t cpu_started = 0;
  bool detail = false;

  Wait(uint64_t event, uint64_t type, unsigned stride = 1) {
    if (!ring || !type) return;
    slot = event == 50 ? 8 + type : type;
    if (event == 43) stride *= 8;
    if (++sample_count[slot] & (stride - 1)) return;
    owner = process;
    exec = image;
    if (!owner) return;
    kind = event;
    category = type;
    started = ipa_perf_now();
    if (selected && main_thread) cpu_started = ipa_perf_clock(CLOCK_THREAD_CPUTIME_ID);
    // Give the selected executable separate quotas so busy services cannot starve it.
    detail = kind == 45 || ipa_perf_admit(ring, slot + (selected ? 16 : 0), started, 5);
    if (detail) {
      operation = ipa_perf_producer(ring);
      ipa_perf_write(ring, IPA_GUEST, kind, started, started, owner, exec, operation, category);
    }
  }

  void finish() {
    // Trap return can run in a fork child. The begin belongs to its parent.
    if (!started || process != owner || image != exec) return;
    uint64_t ended = ipa_perf_now();
    if (ended < started) return;
    if (cpu_started)
      main_cpu_span(kind == 43 ? category : kind == 45 ? 18 : 10 + category, started, ended, cpu_started);
    if (kind != 45)
      ipa_perf_aggregate(ring, &summaries[slot], ended, owner, kind * 100 + category, ended - started);
    if (detail)
      ipa_perf_write(ring, IPA_GUEST, kind + 1, started, ended, owner, exec, operation, category);
    if (ended - started > 50000000 && (detail || ipa_perf_admit(ring, selected ? 20 : 4, ended, 5))) {
      if (!operation) operation = ipa_perf_producer(ring);
      ipa_perf_write(ring, IPA_INCIDENT, kind + 1, started, ended, owner, exec, operation, category);
      // Only already-admitted slow waits. No new clocks or thread lookups
      // on the normal path. Opaque aliases are scoped to the process image.
      if (kind == 50 && wait_role && category >= 1 && category <= 4) {
        thread_alias();
        const uint64_t flags = category | (wait_role << 8) | (gettid() == getpid() ? 65536u : 0u);
        ipa_perf_write(ring, IPA_GUEST, 99, started, ended, owner, operation, wait_thread, flags);
      }
    }
    started = 0;
  }
  ~Wait() { finish(); }
};

inline void received(uint32_t phase, uint64_t guest_time) {
  if (ring && phase <= 3) mark(48, image, phase, guest_time);
}
}  // namespace idroid::performance
