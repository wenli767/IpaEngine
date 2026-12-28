// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef IPA_GPU_MEMORY_LEDGER_H
#define IPA_GPU_MEMORY_LEDGER_H

#include "ipa_gpu_memory.h"

enum { IPA_GPU_MEMORY_OBJECTS = 8192, IPA_GPU_MEMORY_SEARCH = 128 };

typedef struct {
  uint64_t id, size;
  uint32_t heap, references;
} IpaGpuMemoryObject;

typedef struct {
  IpaGpuMemoryObject objects[IPA_GPU_MEMORY_OBJECTS];
  uint64_t used[IPA_GPU_MEMORY_HEAPS];
} IpaGpuMemoryLedger;

// Import and allocation events can refer to the same underlying memory ID.
// Keep one charge for that object until the last reported reference goes away.
static inline int ipa_gpu_memory_change(IpaGpuMemoryLedger* ledger, int add, uint64_t id,
                                        uint64_t size, uint32_t heap) {
  if (id == 0 || (add && heap >= IPA_GPU_MEMORY_HEAPS)) return 0;
  uint64_t hash = id ^ (id >> 33);
  hash ^= (hash * UINT64_C(0xff51afd7ed558ccd)) >> 32;
  IpaGpuMemoryObject* free_slot = 0;
  for (unsigned i = 0; i < IPA_GPU_MEMORY_SEARCH; ++i) {
    IpaGpuMemoryObject* slot = &ledger->objects[(hash + i) % IPA_GPU_MEMORY_OBJECTS];
    if (!slot->references) {
      if (!free_slot) free_slot = slot;
      if (!slot->id) break;
      continue;
    }
    if (slot->id != id) continue;
    if (add) {
      if (slot->size != size || slot->heap != heap || slot->references == UINT32_MAX) return 0;
      ++slot->references;
    } else if (--slot->references == 0) {
      ledger->used[slot->heap] -= slot->size;
    }
    return 1;
  }
  if (!add || !free_slot || size > UINT64_MAX - ledger->used[heap]) return 0;
  free_slot->id = id;
  free_slot->size = size;
  free_slot->heap = heap;
  free_slot->references = 1;
  ledger->used[heap] += size;
  return 1;
}

#endif
