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

inline void mark(uint64_t kind, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0) {
  ipa_perf_mark(ring, IPA_GUEST, kind, process, a, b, c);
}

inline void forked() {
  if (!ring) return;
  process = ipa_perf_process(ring, getpid());
  image = ipa_perf_producer(ring);
  for (auto& count : sample_count) count = 0;
  for (auto& stats : summaries) stats = {};
  selected = 0;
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
  for (auto& stats : summaries) stats = {};
  uint64_t role = 0;
  const char* name = strrchr(path, '/');
  name = name ? name + 1 : path;
  if (foreground && strcmp(path, foreground) == 0) role = 1;
  else if (strstr(path, "/WebKit") || strncmp(name, "com.apple.WebKit.", 17) == 0) role = 5;
  else if (strcmp(name, "backboardd") == 0 || strcmp(name, "SpringBoard") == 0 ||
           strcmp(name, "IPABoard") == 0 || strcmp(name, "ipa-board") == 0) role = 6;
  else if (strstr(path, "/containers/Bundle/Application/")) role = 2;
  selected = role == 1;
  mark(41, image, role);
}

// Only preallocated memory, lock-free atomics and the async-signal-safe monotonic clock.
// A duration's start and end are matched by its sampled operation ID.
struct Wait {
  uint64_t started = 0, operation = 0, owner = 0, exec = 0, category = 0, kind = 0;
  unsigned slot = 0;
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
    if (kind != 45)
      ipa_perf_aggregate(ring, &summaries[slot], ended, owner, kind * 100 + category, ended - started);
    if (detail)
      ipa_perf_write(ring, IPA_GUEST, kind + 1, started, ended, owner, exec, operation, category);
    if (ended - started > 50000000 && (detail || ipa_perf_admit(ring, selected ? 20 : 4, ended, 5))) {
      if (!operation) operation = ipa_perf_producer(ring);
      ipa_perf_write(ring, IPA_INCIDENT, kind + 1, started, ended, owner, exec, operation, category);
    }
    started = 0;
  }
  ~Wait() { finish(); }
};

inline void received(uint32_t phase, uint64_t guest_time) {
  if (ring && phase <= 3) mark(48, image, phase, guest_time);
}
}  // namespace idroid::performance
