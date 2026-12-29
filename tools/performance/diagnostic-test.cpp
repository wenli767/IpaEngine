// SPDX-License-Identifier: GPL-3.0-or-later
#include "ipa_diagnostic.h"
#include <cassert>
#include <cstdio>
using namespace idroid;
int main() {
  auto* h = static_cast<ipa_perf_header*>(mmap(nullptr, IPA_PERF_SIZE, PROT_READ | PROT_WRITE,
      MAP_ANONYMOUS | MAP_PRIVATE, -1, 0));
  assert(h != MAP_FAILED);
  assert(diagnostic::speaker_open(8) == 0);
  performance::ring = h;
  performance::process = 1;
  performance::image = 2;
  auto gen = diagnostic::speaker_open(8);
  assert(gen && diagnostic::speaker_generation(8) == gen);
  auto record = [&](int fd, uint64_t len, ssize_t result, int err = 0, bool known = true) {
    diagnostic::speaker_write(fd, gen, diagnostic::speaker_epoch(fd), len, result, err, known);
  };
  record(8, 16, 16); // format header
  record(8, 384, 384);
  record(8, 384, -1, EAGAIN);
  diagnostic::speaker_dup(8, 9);
  record(9, 384, 192);
  const auto& s = diagnostic::speakers[gen % diagnostic::kAudioEndpoints];
  assert(s.header == 1 && s.calls == 3 && s.attempted == 1152 && s.accepted == 576);
  assert(s.errors == 1 && s.short_writes == 1);
  const auto old_epoch = diagnostic::speaker_epoch(8);
  diagnostic::speaker_forget(8);
  assert(!diagnostic::speaker_generation(8));
  diagnostic::speaker_dup(9, 8);
  diagnostic::speaker_write(8, gen, old_epoch, 384, 384, 0, true);
  assert(s.calls == 3 && h->lost[IPA_GUEST] == 1);
  record(9, 0, 64, 0, false);
  assert(s.unknown == 1);
  ++performance::image;
  assert(!diagnostic::speaker_generation(8) && !diagnostic::speaker_generation(9));
  // Quota and bounded header extension must not affect existing ring layout.
  static_assert(sizeof(ipa_perf_header) <= IPA_PERF_HEADER);
  assert(ipa_perf_admit(h, 35, 1000000000, 1));
  assert(!ipa_perf_admit(h, 35, 1000000000, 1));
  performance::ring = nullptr;
  munmap(h, IPA_PERF_SIZE);
  puts("diagnostic writer accounting, descriptor generation and quota checks passed");
}
