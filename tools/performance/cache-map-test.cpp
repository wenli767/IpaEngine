// SPDX-License-Identifier: GPL-3.0-or-later
// Host-only regression for the signal-safe mapping identity. No device or IPA.
#include "ipa_cache_map.h"
#include <cassert>
using idroid::loader::FaultCacheMap;
using idroid::loader::lookup_fault_cache_map;
int main() {
  FaultCacheMap maps[2]{};
  maps[0].start = 0x10000; maps[0].end = 0x11000;
  maps[0].file_offset = 0x4000; maps[0].initial_prot = 5;
  maps[1].start = 0x20000; maps[1].end = 0x21000;
  FaultCacheMap out{};
  assert(!lookup_fault_cache_map(maps, 2, false, 0x10000, &out)); // stale/incomplete
  assert(!lookup_fault_cache_map(maps, 2, true, 0x10001, &out));  // unaligned
  assert(!lookup_fault_cache_map(maps, 2, true, 0x10ffc, nullptr));
  assert(!lookup_fault_cache_map(maps, 2, true, 0x11000, &out)); // out of range
  assert(!lookup_fault_cache_map(maps, 2, true, 0x30000, &out)); // unknown
  assert(lookup_fault_cache_map(maps, 2, true, 0x10ffc, &out));
  assert(out.start == 0x10000 && out.file_offset == 0x4000 && out.initial_prot == 5);
  assert(lookup_fault_cache_map(maps, 2, true, 0x20000, &out));
  assert(out.start == 0x20000);
}
