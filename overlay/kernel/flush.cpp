// SPDX-License-Identifier: GPL-3.0-or-later

#include "flush.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>

namespace idroid::flush {

void present(uint64_t lo, uint64_t hi) {
  static const uint64_t page = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
  auto flush = [](uint64_t a, uint64_t b) {
    if (a < b) __builtin___clear_cache(reinterpret_cast<char*>(a), reinterpret_cast<char*>(b));
  };
  unsigned char in[1024];
  for (uint64_t at = lo & ~(page - 1); at < hi;) {
    const uint64_t end = std::min(at + sizeof in * page, (hi + page - 1) & ~(page - 1));
    if (mincore(reinterpret_cast<void*>(at), end - at, in) != 0) {
      flush(std::max(at, lo), std::min(end, hi));  // not known: all of it
      at = end;
      continue;
    }
    const size_t n = (end - at) / page;
    for (size_t i = 0; i < n;) {
      if (!(in[i] & 1)) { ++i; continue; }
      size_t j = i;
      while (j < n && (in[j] & 1)) ++j;
      flush(std::max(at + i * page, lo), std::min(at + j * page, hi));
      i = j;
    }
    at = end;
  }
}

}  // namespace idroid::flush
