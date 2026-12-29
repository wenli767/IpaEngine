// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef IPA_GPU_MEMORY_H
#define IPA_GPU_MEMORY_H

#include <stdint.h>

enum {
  IPA_GPU_MEMORY_HEAPS = 16,
  IPA_GPU_MEMORY_NONE = 0,
  IPA_GPU_MEMORY_REPORT = 1,
  IPA_GPU_MEMORY_BUDGET = 2,
};

typedef struct {
  uint64_t mode, heaps, failures, lost;
  uint64_t used[IPA_GPU_MEMORY_HEAPS], budget[IPA_GPU_MEMORY_HEAPS];
} IpaGpuMemorySample;

typedef int (*IpaGpuMemorySampler)(IpaGpuMemorySample*);

#endif
