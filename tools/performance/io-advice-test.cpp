// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../overlay/kernel/io_advice.h"
#include <cassert>
#include <cstdint>
#include <cstdio>

int main() {
  using namespace idroid::io_advice;
  int out = -1;
  assert(translate_madvise(0, &out) && out == MADV_NORMAL);
  assert(translate_madvise(1, &out) && out == MADV_RANDOM);
  assert(translate_madvise(2, &out) && out == MADV_SEQUENTIAL);
  assert(translate_madvise(3, &out) && out == MADV_WILLNEED);
  for (int n : {5, 7, 11}) assert(!translate_madvise(n, &out));
  assert(!translate_madvise(3, nullptr));
  uint64_t lo = 0, bytes = 0;
  assert(aligned(0x11010, 20000, 4096, 0x10000, 0x50000, &lo, &bytes));
  assert(lo == 0x11000 && bytes == 0x5000);
  assert(!aligned(0xFFFF, 20, 4096, 0x10000, 0x50000, &lo, &bytes));
  assert(!aligned(UINT64_MAX - 8, 100, 4096, 0x10000, UINT64_MAX, &lo, &bytes));
  assert(!aligned(0x11000, 0, 4096, 0x10000, 0x50000, &lo, &bytes));
  assert(!aligned(0x11000, 4096, 3000, 0x10000, 0x50000, &lo, &bytes));
  assert(!aligned(0x4ff00, 1000, 4096, 0x10000, 0x50000, &lo, &bytes));
  assert(aligned(0x11010, 1000, 16384, 0x10000, 0x50000, &lo, &bytes));
  assert(lo == 0x10000 && bytes == 16384);
  uint64_t total = 0;
  int calls = 0;
  const auto advised = willneed(0x10000000, 40ull << 20, [&](uint64_t addr, uint64_t length) {
    assert(addr == 0x10000000 + total && length <= kChunk);
    total += length;
    ++calls;
  });
  assert(advised == kMaxReadAhead && total == kMaxReadAhead && calls == 16);
  assert(willneed(0, 0, [&](uint64_t, uint64_t) { assert(false); }) == 0);
  puts("bounded Darwin I/O advice translation/alignment/chunking passed");
}
