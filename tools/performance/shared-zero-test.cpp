// SPDX-License-Identifier: GPL-3.0-or-later
#include "shared_zero.h"
#include "flush.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

int main() {
  const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
  const size_t len = page * 64;
  auto* m = static_cast<unsigned char*>(mmap(nullptr, len, PROT_READ | PROT_WRITE,
                                           MAP_SHARED | MAP_ANONYMOUS, -1, 0));
  assert(m != MAP_FAILED);
  auto* alias = static_cast<unsigned char*>(mremap(m, 0, len, MREMAP_MAYMOVE));
  assert(alias != MAP_FAILED);
  (void)madvise(m, len, MADV_NOHUGEPAGE);
  (void)madvise(alias, len, MADV_NOHUGEPAGE);
  std::memset(m, 5, len);
  auto lo = reinterpret_cast<uint64_t>(m);
  auto can_store = [](uint64_t at) {
    auto* p = reinterpret_cast<volatile unsigned char*>(at);
    *p = *p;
    return true;
  };
  using idroid::shared_zero::give_back;
  assert(!give_back(lo, lo + len, "/memfd:gpu (deleted)", can_store));
  assert(!give_back(lo + 1, lo + len, "/dev/zero (deleted)", can_store));
  assert(!give_back(lo, lo + len, "/dev/zero (deleted)", [](uint64_t) { return false; }));
  assert(alias[page] == 5);
  assert(give_back(lo + page, lo + len, " /dev/zero (deleted)", can_store));
  std::vector<unsigned char> resident(len / page);
  assert(mincore(m, len, resident.data()) == 0);
  assert(resident[0] & 1);
  for (size_t i = 1; i < resident.size(); ++i) assert(!(resident[i] & 1));
  for (size_t i = 0; i < len; ++i) assert(alias[i] == (i < page ? 5 : 0));

  // The existing residency-aware cache helper must not commit untouched
  // pages on a code alias. This checks residency on the available host;
  // instruction-cache execution correctness still requires an arm64 device.
  assert(give_back(lo, lo + len, "/dev/zero (deleted)", can_store));
  m[page] = 17;
  idroid::flush::present(reinterpret_cast<uint64_t>(alias),
                         reinterpret_cast<uint64_t>(alias) + len);
  assert(mincore(m, len, resident.data()) == 0);
  for (size_t i = 0; i < resident.size(); ++i) assert(bool(resident[i] & 1) == (i == 1));
  assert(alias[page] == 17);
  assert(munmap(alias, len) == 0);
  assert(munmap(m, len) == 0);
  puts("shared anonymous reclamation and sparse cache range: passed");
}
