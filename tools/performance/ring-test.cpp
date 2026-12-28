// SPDX-License-Identifier: GPL-3.0-or-later
#include "ipa_perf_guest.h"

#include <algorithm>
#include <cassert>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <sys/wait.h>
#include <thread>
#include <vector>

namespace {
constexpr uint64_t kBoot = 19;
volatile sig_atomic_t called = 0;

void in_signal(int) {
  idroid::performance::Wait wait(43, 1);
  called = 1;
}

void initialize(int fd, uint64_t token) {
  assert(ftruncate(fd, IPA_PERF_SIZE) == 0);
  const uint64_t header[] = {IPA_PERF_MAGIC, token};
  assert(pwrite(fd, header, sizeof header, 0) == sizeof header);
}

uint64_t benchmark(ipa_perf_header* h, unsigned n) {
  const uint64_t start = ipa_perf_now();
  for (unsigned i = 0; i < n; ++i) {
    // Model low-rate bookkeeping followed by one optional bounded event.
    asm volatile("" : : "r"(i) : "memory");
    ipa_perf_mark(h, IPA_GPU, 63, 1, i, 0, 0);
  }
  return ipa_perf_now() - start;
}
}  // namespace

int main() {
  static_assert(sizeof(ipa_perf_record) == 64);
  static_assert(sizeof(ipa_perf_header) <= IPA_PERF_HEADER);
  static_assert(offsetof(ipa_perf_header, cursor) == 64);
  static_assert(offsetof(ipa_perf_header, lost) == 112);
  size_t bytes = IPA_PERF_HEADER;
  for (auto slots : ipa_perf_slots) bytes += slots * sizeof(ipa_perf_record);
  assert(bytes == IPA_PERF_SIZE);

  char path[] = "/tmp/ipa-perf-test.XXXXXX";
  int fd = mkstemp(path);
  assert(fd >= 0);
  initialize(fd, kBoot);
  assert(!ipa_perf_open(path, kBoot + 1));
  auto* ring = ipa_perf_open(path, kBoot);
  assert(ring);
  close(fd);
  const uint64_t parent = ipa_perf_process(ring, getpid());
  assert(parent && ipa_perf_process(ring, getpid()) == parent);
  assert(ipa_perf_identity(ring, getpid(), 1) != ipa_perf_identity(ring, getpid(), 2));

  std::vector<std::thread> writers;
  for (unsigned i = 0; i < 4; ++i) {
    writers.emplace_back([ring, i] {
      for (unsigned j = 0; j < 50000; ++j) ipa_perf_mark(ring, IPA_ANDROID, 25, i, j, j + 1, j + 2);
    });
  }
  for (auto& t : writers) t.join();
  assert(ring->cursor[IPA_ANDROID] == 200000);
  auto* android = reinterpret_cast<ipa_perf_record*>(reinterpret_cast<char*>(ring) +
      IPA_PERF_HEADER + ipa_perf_slots[IPA_META] * sizeof(ipa_perf_record));
  for (unsigned i = 0; i < ipa_perf_slots[IPA_ANDROID]; ++i) {
    const auto& r = android[i];
    assert(r.sequence && r.sequence <= ring->cursor[IPA_ANDROID]);
    assert((r.sequence - 1) % ipa_perf_slots[IPA_ANDROID] == i);
    assert(r.event == 25 && r.a + 1 == r.b && r.b + 1 == r.c && r.begin == r.end);
  }
  auto* meta = reinterpret_cast<ipa_perf_record*>(reinterpret_cast<char*>(ring) + IPA_PERF_HEADER);
  meta[0].sequence = IPA_PERF_BUSY | 1;
  ipa_perf_mark(ring, IPA_META, 1, 0, 0, 0, 0);
  assert(ring->lost[IPA_META] == 1);

  idroid::performance::ring = ring;
  idroid::performance::forked();
  assert(idroid::performance::process == parent);
  assert(signal(SIGUSR1, in_signal) != SIG_ERR);
  assert(raise(SIGUSR1) == 0 && called);
  assert(ring->cursor[IPA_GUEST] == 3);
  const pid_t child = fork();
  assert(child != -1);
  if (child == 0) {
    idroid::performance::forked();
    assert(idroid::performance::process && idroid::performance::process != parent);
    assert(raise(SIGUSR1) == 0);
    _exit(0);
  }
  int status;
  assert(waitpid(child, &status, 0) == child && status == 0);
  assert(ring->cursor[IPA_GUEST] == 6);

  char old[128];
  snprintf(old, sizeof old, "%s.old", path);
  assert(rename(path, old) == 0);
  fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
  assert(fd >= 0);
  initialize(fd, kBoot + 1);
  assert(!ipa_perf_open(path, kBoot));
  auto* next = ipa_perf_open(path, kBoot + 1);
  assert(next);
  ipa_perf_mark(ring, IPA_META, 3, 0, 0, 0, 0);
  assert(next->cursor[IPA_META] == 0);

  constexpr unsigned n = 500000;
  uint64_t off[5], on[5];
  for (unsigned i = 0; i < 5; ++i) {
    off[i] = benchmark(nullptr, n);
    on[i] = benchmark(next, n);
  }
  std::sort(off, off + 5);
  std::sort(on, on + 5);
  printf("Synthetic ring loop, median of five x %u iterations: OFF %.2f ns/event, ON %.2f ns/event\n",
         n, off[2] / double(n), on[2] / double(n));
  close(fd);
  munmap(next, IPA_PERF_SIZE);
  munmap(ring, IPA_PERF_SIZE);
  unlink(path);
  unlink(old);
}
