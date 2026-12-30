// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

namespace idroid::loader {

// A bounded, pre-parsed identity of a shared-cache executable mapping. No paths,
// allocation, locks, file reads or /proc walks are needed at a fatal signal.
struct FaultCacheMap {
  uint64_t start, end, file_offset;
  uint32_t initial_prot;
  uint8_t uuid[16];
  char subcache[24];  // validated filename suffix only; never a guest path
};

inline bool lookup_fault_cache_map(const FaultCacheMap* maps, size_t count, bool valid,
                                   uint64_t pc, FaultCacheMap* out) {
  if (!valid || !maps || !out || (pc & 3)) return false;
  for (size_t i = 0; i < count; ++i) {
    if (pc >= maps[i].start && pc < maps[i].end &&
        maps[i].end - pc >= sizeof(uint32_t)) {
      *out = maps[i];
      return true;
    }
  }
  return false;
}

bool fault_cache_map(uint64_t pc, FaultCacheMap* out);

}  // namespace idroid::loader
