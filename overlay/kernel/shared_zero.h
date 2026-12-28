// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

namespace idroid::shared_zero {

// From iDroid #4870: shared anonymous MAP_JIT pages can be deallocated
// instead of written with zeroes. Never discard a file, a memfd/IOSurface,
// or a mapping on which a guest store would fail. MADV_REMOVE zeroes all
// aliases; on unsupported kernels the caller uses the existing write path.
template <typename CanStore>
bool give_back(uint64_t lo, uint64_t hi, const char* path, CanStore can_store) {
  while (*path == ' ') ++path;
  if (std::strcmp(path, "/dev/zero") != 0 &&
      std::strcmp(path, "/dev/zero (deleted)") != 0) return false;
  const long page = sysconf(_SC_PAGESIZE);
  if (page <= 0 || hi <= lo || lo % page || hi % page) return false;
  for (uint64_t at = lo; at < hi; at += static_cast<uint64_t>(page))
    if (!can_store(at)) return false;
  return madvise(reinterpret_cast<void*>(lo), hi - lo, MADV_REMOVE) == 0;
}

}  // namespace idroid::shared_zero
