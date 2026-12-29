// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>

// Bounded advisory I/O hints only. Never allocate or materialize firmware
// holes in the lazy store; never change the guest syscall's success/failure
// semantics because Linux or Android refused an optional hint.
namespace idroid::io_advice {
inline constexpr uint64_t kMaxReadAhead = uint64_t{16} << 20;
inline constexpr uint64_t kChunk = uint64_t{1} << 20;

inline bool translate_madvise(uint64_t guest, int* out) {
  if (!out) return false;
  switch (guest) {
    case 0: *out = MADV_NORMAL; return true;
    case 1: *out = MADV_RANDOM; return true;
    case 2: *out = MADV_SEQUENTIAL; return true;
    case 3: *out = MADV_WILLNEED; return true;
    default: return false; // MADV_FREE/ZERO are handled separately.
  }
}

// The host page size may be 4K or 16K. Invalid, overflowed or out-of-guest
// advice is ignored rather than accessing the host's private address space.
inline bool aligned(uint64_t addr, uint64_t len, uint64_t page,
                    uint64_t lower, uint64_t upper,
                    uint64_t* start, uint64_t* size) {
  if (!start || !size || !page || (page & (page - 1)) || !len ||
      addr < lower || addr >= upper || len > upper - addr) return false;
  const uint64_t mask = page - 1;
  const uint64_t lo = addr & ~mask;
  if (lo < lower) return false;
  const uint64_t end_raw = addr + len;
  if (end_raw > upper || end_raw > UINT64_MAX - mask) return false;
  const uint64_t hi = (end_raw + mask) & ~mask;
  if (hi <= lo || hi > upper) return false;
  *start = lo; *size = hi - lo;
  return true;
}

template <class Fn>
uint64_t willneed(uint64_t addr, uint64_t bytes, Fn&& operation) {
  const uint64_t bound = std::min(bytes, kMaxReadAhead);
  for (uint64_t off = 0; off < bound; off += kChunk)
    operation(addr + off, std::min(kChunk, bound - off));
  return bound;
}
} // namespace idroid::io_advice
