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

inline void mark(uint64_t kind, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0) {
  ipa_perf_mark(ring, IPA_GUEST, kind, process, a, b, c);
}

inline void forked() {
  if (!ring) return;
  process = ipa_perf_process(ring, getpid());
  image = ipa_perf_producer(ring);
  for (auto& count : sample_count) count = 0;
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
  image = ipa_perf_producer(ring);
  uint64_t role = 0;
  const char* name = strrchr(path, '/');
  name = name ? name + 1 : path;
  if (foreground && strcmp(path, foreground) == 0) role = 1;
  else if (strstr(path, "/WebKit") || strncmp(name, "com.apple.WebKit.", 17) == 0) role = 5;
  else if (strcmp(name, "backboardd") == 0 || strcmp(name, "SpringBoard") == 0 ||
           strcmp(name, "IPABoard") == 0 || strcmp(name, "ipa-board") == 0) role = 6;
  else if (strstr(path, "/containers/Bundle/Application/")) role = 2;
  mark(41, image, role);
}

// Only preallocated memory, lock-free atomics and the async-signal-safe monotonic clock.
// A duration's start and end are matched by its sampled operation ID.
struct Wait {
  uint64_t started = 0, operation = 0, owner = 0, exec = 0, category = 0, kind = 0;

  Wait(uint64_t event, uint64_t type, unsigned stride = 1) {
    if (!ring || !type) return;
    const unsigned slot = event == 50 ? 8 + type : type;
    if (++sample_count[slot] & (stride - 1)) return;
    owner = process;
    exec = image;
    if (!owner) return;
    kind = event;
    category = type;
    operation = ipa_perf_producer(ring);
    started = ipa_perf_now();
    ipa_perf_write(ring, IPA_GUEST, kind, started, started, owner, exec, operation, category);
  }

  void finish() {
    // Trap return can run in a fork child. The begin belongs to its parent.
    if (!started || process != owner || image != exec) return;
    uint64_t ended = ipa_perf_now();
    ipa_perf_write(ring, IPA_GUEST, kind + 1, started, ended, owner, exec, operation, category);
    if (ended >= started && ended - started > 50000000)
      ipa_perf_write(ring, IPA_INCIDENT, kind + 1, started, ended, owner, exec, operation, category);
    started = 0;
  }
  ~Wait() { finish(); }
};

inline void received(uint32_t phase, uint64_t guest_time) {
  if (ring && phase <= 3) mark(48, image, phase, guest_time);
}
}  // namespace idroid::performance
