// SPDX-License-Identifier: GPL-3.0-or-later

// fcntl's F_PREALLOCATE: reserves disk space for a file beyond its end. Core ML makes its files this way.
#pragma once

#include <cstdint>

namespace idroid::prealloc {

constexpr int kCommand = 42;  // F_PREALLOCATE

// fstore_t from Darwin sys/fcntl.h.
struct Store {
  uint32_t flags;
  int32_t posmode;
  int64_t offset, length, allocated;
};
static_assert(sizeof(Store) == 32);

// Does what `store` asks for fd's file, whose size stays the same, and sets `allocated`. Gives 0 or a
// Linux errno. EINVAL for a file of audiomxd's models: with these made, it loads all of iOS's audio models
// (70 MB to download, 100 MB on the disk) at the first sound after each start of iOS.
int reserve(int fd, Store* store);

}  // namespace idroid::prealloc
