// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ipa_perf.h"

inline ipa_perf_header* ipa_perf_gpu = nullptr;
inline uint64_t ipa_perf_host = 0;

inline void ipa_gpu_mark(uint64_t event, uint64_t source, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0) {
  if (!ipa_perf_gpu) return;
  const uint64_t now = ipa_perf_now();
  ipa_perf_write(ipa_perf_gpu, IPA_GPU, event, now, now, source, a, b, c);
  if (event == 69 && b) {
    static struct ipa_perf_aggregate deliveries = {};
    static uint64_t previous = 0;
    const uint64_t last = __atomic_exchange_n(&previous, now, __ATOMIC_RELAXED);
    ipa_perf_aggregate(ipa_perf_gpu, &deliveries, now, source, event, last && now > last ? now - last : 0);
  }
}

class IpaGpuSpan {
 public:
  IpaGpuSpan(uint64_t category, uint64_t source) : category_(category), source_(source) {
    if (!ipa_perf_gpu || !category) return;
    operation_ = ipa_perf_producer(ipa_perf_gpu);
    begin_ = ipa_perf_now();
    ipa_perf_write(ipa_perf_gpu, IPA_GPU, 67, begin_, begin_, source_, category_, operation_, 0);
  }

  void finish(uint64_t result = 0) {
    if (!begin_) return;
    const uint64_t end = ipa_perf_now();
    ipa_perf_write(ipa_perf_gpu, IPA_GPU, 68, begin_, end, source_, category_, operation_, result);
    if (end >= begin_ && end - begin_ > 50000000)
      ipa_perf_write(ipa_perf_gpu, IPA_INCIDENT, 68, begin_, end, source_, category_, operation_, result);
    begin_ = 0;
  }

  ~IpaGpuSpan() { finish(); }

 private:
  uint64_t category_, source_, operation_ = 0, begin_ = 0;
};
