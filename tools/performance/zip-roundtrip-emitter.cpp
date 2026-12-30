// SPDX-License-Identifier: GPL-3.0-or-later
// Host test only: production ipa_perf_write emits the accepted assessment fixture.
#include "ipa_perf.h"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const int fd = open(argv[1], O_CREAT | O_TRUNC | O_RDWR, 0600);
  if (fd < 0 || ftruncate(fd, IPA_PERF_SIZE) != 0) return 3;
  void* memory = mmap(nullptr, IPA_PERF_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if (memory == MAP_FAILED) return 4;
  auto* ring = static_cast<ipa_perf_header*>(memory);
  ring->magic = IPA_PERF_MAGIC;
  ring->boot = 99;
  ring->begin = 0;
  ring->wall_millis = 1800000000000ULL;
  ring->clock_ticks = 100;
  unsigned p;
  uint64_t event, begin, end, source, a, b, c;
  while (std::cin >> p >> event >> begin >> end >> source >> a >> b >> c) {
    if (p > IPA_SUMMARY) return 5;
    ipa_perf_write(ring, static_cast<ipa_perf_partition>(p),
                   event, begin, end, source, a, b, c);
  }
  if (!std::cin.eof() || msync(memory, IPA_PERF_SIZE, MS_SYNC) != 0) return 6;
  munmap(memory, IPA_PERF_SIZE);
  return 0;
}
