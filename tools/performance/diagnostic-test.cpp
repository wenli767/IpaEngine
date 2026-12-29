// SPDX-License-Identifier: GPL-3.0-or-later
#include "ipa_diagnostic.h"
#include <cassert>
#include <cstdio>
// The host-only ring test has no Android guest kernel; inject a fixed
// requested/effective writer policy without widening the production ABI.
static int pcm_repairs = 0;
namespace idroid::threads {
uint32_t current_qos_state() { return 0x10; } // requested realtime
int reconcile_pcm_writer_nice() { ++pcm_repairs; return 2; } // effective priority repaired
}
using namespace idroid;
int main() {
  auto* h = static_cast<ipa_perf_header*>(mmap(nullptr, IPA_PERF_SIZE, PROT_READ | PROT_WRITE,
      MAP_ANONYMOUS | MAP_PRIVATE, -1, 0));
  assert(h != MAP_FAILED);
  assert(diagnostic::speaker_open(8) == 0);
  // Functional PCM correction is independent of Share logs. Header-open is
  // never counted, and fd duplication/close cannot leak eligibility.
  assert(diagnostic::pcm_marked(8));
  diagnostic::pcm_written(8, 16, 16); // format header only
  assert(pcm_repairs == 0);
  diagnostic::pcm_written(8, 384, 384); // first real PCM writer
  assert(pcm_repairs == 1);
  diagnostic::speaker_dup(8, 9);
  assert(diagnostic::pcm_marked(9));
  diagnostic::speaker_forget(8);
  assert(!diagnostic::pcm_marked(8));
  diagnostic::pcm_written(8, 384, 384);
  assert(pcm_repairs == 1);
  diagnostic::speaker_forget(9);
  assert(!diagnostic::pcm_marked(9));
  diagnostic::speaker_open(10);
  diagnostic::pcm_written(10, 20, 20); // unrecognized header: fail closed
  diagnostic::pcm_written(10, 384, 384);
  assert(pcm_repairs == 1);
  diagnostic::speaker_forget(10);
  diagnostic::speaker_open(11);
  assert(diagnostic::pcm_marked(11));
  diagnostic::pcm_reset_for_exec();
  assert(!diagnostic::pcm_marked(11));
  diagnostic::pcm_written(11, 16, 16);
  diagnostic::pcm_written(11, 384, 384);
  assert(pcm_repairs == 1); // exec cannot reuse an old speaker token
  diagnostic::speaker_forget(11);
  performance::ring = h;
  performance::process = ipa_perf_identity(h, 100, 10);
  performance::image = 2;
  performance::sampler_thread = ipa_perf_identity(h, 999, 11);
  auto gen = diagnostic::speaker_open(8);
  assert(gen && diagnostic::speaker_generation(8) == gen);
  auto record = [&](int fd, uint64_t len, ssize_t result, int err = 0, bool known = true) {
    diagnostic::speaker_write(fd, gen, diagnostic::speaker_epoch(fd), len, result, err, known);
    diagnostic::pcm_written(fd, known ? len : 0, result);
  };
  record(8, 16, 16); // format header
  uint64_t target[8];
  assert(!ipa_perf_writer_snapshot(h, target)); // opener is not the PCM writer
  record(8, 384, 384);
  assert(ipa_perf_writer_snapshot(h, target));
  assert(target[0] == gen && target[1] == performance::process && target[4] == performance::sampler_thread);
  assert(target[7] == (uint64_t(999) << 32 | 11));
  // Real writer changes to a later task, no directory-order dependency.
  performance::wait_thread = 0;
  performance::sampler_thread = ipa_perf_identity(h, 1001, 12);
  record(8, 384, -1, EAGAIN);
  assert(ipa_perf_writer_snapshot(h, target) && target[4] == performance::sampler_thread);
  assert(target[7] == (uint64_t(1001) << 32 | 12));
  ipa_perf_writer_retire(h, performance::process, performance::image + 1);
  assert(ipa_perf_writer_snapshot(h, target));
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
  ipa_perf_writer_retire(h, performance::process, performance::image);
  assert(!ipa_perf_writer_snapshot(h, target));
  ++performance::image;
  assert(!diagnostic::speaker_generation(8) && !diagnostic::speaker_generation(9));
  // Quota and bounded header extension must not affect existing ring layout.
  static_assert(sizeof(ipa_perf_header) <= IPA_PERF_HEADER);
  assert(ipa_perf_admit(h, 35, 1000000000, 1));
  assert(!ipa_perf_admit(h, 35, 1000000000, 1));
  // The generic traffic quota cannot consume the compiler reservation.
  for (unsigned i = 0; i < 12; ++i) assert(ipa_perf_ipc_admit(h, 2000000000, 0));
  assert(!ipa_perf_ipc_admit(h, 2000000000, 0));
  for (unsigned i = 0; i < 4; ++i) assert(ipa_perf_ipc_admit(h, 2000000000, 1));
  assert(!ipa_perf_ipc_admit(h, 2000000000, 1));
  for (uint64_t key = 128; key < 128 * 500; key += 128) {
    assert(ipa_perf_ipc_slot(key, 0) < 48);
    assert(ipa_perf_ipc_slot(key, 1) >= 48 && ipa_perf_ipc_slot(key, 1) < 64);
  }
  performance::ring = nullptr;
  munmap(h, IPA_PERF_SIZE);
  puts("diagnostic writer accounting, descriptor generation and quota checks passed");
}
