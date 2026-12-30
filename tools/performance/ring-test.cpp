// SPDX-License-Identifier: GPL-3.0-or-later
#include "ipa_perf_guest.h"
#include "ipa_audio_stats.h"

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
  for (int i = 0; i < 8; ++i) {
    idroid::performance::Wait wait(43, 1);
  }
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
  static_assert(offsetof(ipa_perf_header, lost) == 128);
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

  constexpr uint64_t mib = 1u << 20;
  uint64_t surface[5];
  assert(!ipa_perf_surface_snapshot(ring, surface));
  ipa_perf_surface_delta(ring, 1024 * mib, 4 * mib, 0, 1);
  ipa_perf_surface_delta(ring, 0, 0, 4 * mib, 0);
  ipa_perf_surface_delta(ring, 0, 2 * mib, 0, 1);
  assert(ipa_perf_surface_snapshot(ring, surface) == 1);
  assert(surface[0] == 1024 * mib && surface[1] == 6 * mib);
  assert(surface[2] == 4 * mib && surface[3] == 2 && surface[4] == 6 * mib);
  ipa_perf_surface_delta(ring, 0, -4 * static_cast<int64_t>(mib), -4 * static_cast<int64_t>(mib), -1);
  assert(ipa_perf_surface_snapshot(ring, surface) == 1);
  assert(surface[1] == 2 * mib && surface[2] == 0 && surface[4] == 6 * mib);
  ipa_perf_surface_delta(ring, 0, -3 * static_cast<int64_t>(mib), 0, -1);
  assert(ipa_perf_surface_snapshot(ring, surface) == -1);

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
  assert(ring->cursor[IPA_GUEST] == 2);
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
  assert(ring->cursor[IPA_GUEST] == 4);

  // Instruction sampling is off by default, gated to the selected guest and
  // WebKit; the record retains the original instruction and PC, not registers.
  using namespace idroid::performance;
  const auto before_isa = ring->cursor[IPA_GUEST];
  isa_until = 1;
  { IsaSample sample(0x180001234, 0x1e7e0020); }
  assert(ring->cursor[IPA_GUEST] == before_isa);
  exec("/System/Library/WebKit/com.apple.WebKit.WebContent");
  assert(isa_enabled);
  isa_until = 1;
  { IsaSample sample(0x180001234, 0x1e7e0020); }
  assert(ring->cursor[IPA_GUEST] == before_isa + 1);
  auto* guest = reinterpret_cast<ipa_perf_record*>(reinterpret_cast<char*>(ring) +
      IPA_PERF_HEADER + (ipa_perf_slots[0] + ipa_perf_slots[1]) * sizeof(ipa_perf_record));
  assert(guest[before_isa].event == 92 && guest[before_isa].a == 0x180001234);
  assert(guest[before_isa].b == ((1ull << 32) | 0x1e7e0020));
  assert(guest[before_isa].source == parent);
  assert(isa_until >= 2048 && isa_until <= 6143);
  exec("/System/Library/standalone");
  assert(!isa_enabled);

  // A marked load and main-thread evidence must survive the unrelated GPU wrap.
  const auto phase_begin = ipa_perf_now();
  ipa_perf_write(ring, IPA_META, 12, phase_begin, phase_begin, 0, 1, 1, 0);
  idroid::performance::foreground = "/AppProduction";
  idroid::performance::exec("/AppProduction");
  assert(idroid::performance::main_thread);
  const auto cpu = ipa_perf_clock(CLOCK_THREAD_CPUTIME_ID);
  assert(cpu);
  idroid::performance::main_cpu_span(11, phase_begin, phase_begin + 20000000, cpu);
  const auto phase_end = phase_begin + 2000000000;
  idroid::performance::main_cpu_span(11, phase_end, phase_end, cpu);
  ipa_perf_write(ring, IPA_META, 12, phase_end, phase_end, 0, 2, 1, 0);
  assert(ring->cursor[IPA_GUEST] == 6);
  assert(ring->cursor[IPA_INCIDENT] == 1);


  // Real slow-wait hook with a synthetic start, for both leader and worker.
  exec("/sbin/backboardd");
  auto check_wait = [&](bool leader) {
    Wait wait(50, 1);
    wait.started = ipa_perf_now() - 60000000;
    wait.finish();
    const auto& row = guest[ring->cursor[IPA_GUEST] - 1];
    assert(row.event == 99 && row.source == parent && row.a == wait.operation && row.b);
    assert(row.c == (1u | (6u << 8) | (leader ? 65536u : 0u)));
    return row.b;
  };
  const auto leader_id = check_wait(true);
  std::thread worker([&] { assert(check_wait(false) != leader_id); });
  worker.join();

  idroid::hostlink::AudioStats speaker;
  speaker.receive(3840, 3840, true, true);
  speaker.last = ipa_perf_now() - 40000000;
  speaker.receive(3840, 80000, false, true);
  speaker.receive(480, 0, false, false);
  assert(speaker.packets == 3 && speaker.bytes == 8160 && speaker.dropped == 4320);
  assert(speaker.peak == 80000 && speaker.budget == 17);
  for (int n = 0; n < 20; ++n) speaker.event(8, 0, 0);
  assert(speaker.suppressed == 3);
  speaker.totals();
  const auto& stats = guest[ring->cursor[IPA_GUEST] - 2];
  assert(stats.event == 96 && stats.a == 3 && stats.c == 3);

  // Model a five-minute S20 run with 9 million raw guest attempts and a
  // busy GPU tail. Identity and slow-stage summaries survive independently.
  auto* identity = reinterpret_cast<ipa_perf_record*>(reinterpret_cast<char*>(ring) +
      IPA_PERF_HEADER + (size_t)(IPA_PERF_SIZE - IPA_PERF_HEADER) -
      (ipa_perf_slots[IPA_IDENTITY] + ipa_perf_slots[IPA_SUMMARY]) * sizeof(ipa_perf_record));
  const uint64_t mappings = ring->cursor[IPA_IDENTITY];
  ipa_perf_mark(ring, IPA_GPU, 60, 17, 1, 0, 0);
  ipa_perf_mark(ring, IPA_GPU, 61, 18, 17, parent, 0);
  ipa_perf_mark(ring, IPA_GPU, 62, 19, 18, 17, 0);
  // A real Tiny You opening-to-playable investigation requires *both* manual
  // markers and the request/provider/reply/client evidence, not just marker
  // retention after sustained gameplay frame and guest trace traffic.
  const uint64_t ipc_first = ring->cursor[IPA_GUEST];
  const uint64_t reply_generation = (uint64_t{2} << 32) | 9;
  const uint64_t service_generation = (uint64_t{8} << 32) | 3;
  ipa_perf_mark(ring, IPA_GUEST, 133, 30, reply_generation,
                service_generation, (uint64_t{1} << 32) | 31);
  ipa_perf_mark(ring, IPA_GUEST, 133, 40, reply_generation,
                service_generation, (uint64_t{4} << 32) | 31);
  ipa_perf_mark(ring, IPA_GUEST, 133, 40, reply_generation,
                30, (uint64_t{2} << 32) | 132);
  ipa_perf_mark(ring, IPA_GUEST, 133, 30, reply_generation,
                51, (uint64_t{3} << 32) | 132);
  ipa_perf_write(ring, IPA_GUEST, 134, phase_begin, phase_end,
                 30, reply_generation, 51, 1);
  assert(ring->cursor[IPA_GUEST] == ipc_first + 5);
  // Exact IPC dequeue lookup must recognize both normal and compiler-reserved
  // messages, and reject a recycled/colliding pointer that was not enrolled.
  const uint64_t generic_key = 0x1000, compiler_key = 0x2000;
  auto& generic_slot = ring->diagnostic_ipc[ipa_perf_ipc_slot(generic_key, 0)];
  auto& compiler_slot = ring->diagnostic_ipc[ipa_perf_ipc_slot(compiler_key, 1)];
  generic_slot.key = generic_key;
  compiler_slot.key = compiler_key;
  assert(ipa_perf_ipc_tracked(ring, generic_key));
  assert(ipa_perf_ipc_tracked(ring, compiler_key));
  assert(!ipa_perf_ipc_tracked(ring, 0x3000));
  compiler_slot.key = 0;
  assert(!ipa_perf_ipc_tracked(ring, compiler_key));
  generic_slot.key = 0;
  const uint64_t guest_before = ring->cursor[IPA_GUEST];
  struct ipa_perf_aggregate sample = {};
  for (uint64_t second = 1; second <= 325; ++second) {
    const uint64_t now = second * 1000000000ull;
    for (unsigned call = 0; call < 28000; ++call) {
      if (ipa_perf_admit(ring, 15, now, 5)) {
        ipa_perf_write(ring, IPA_GUEST, 50, now, now, 1, 2, call, 7);
        ipa_perf_write(ring, IPA_GUEST, 51, now, now + 1, 1, 2, call, 7);
      }
      if ((call & 127) == 0)
        ipa_perf_aggregate(ring, &sample, now, 1, 5007, 9000000);
    }
    // 120 Hz display, every fourth SwapEnd sampled (30/s), with actual
    // guest-side frame stages sharing IPA_GUEST with the opening IPC evidence.
    for (unsigned frame = 0; frame < 30; ++frame) {
      const auto key = second * 30 + frame;
      for (uint64_t stage : {1ull, 2ull, 3ull, 4ull, 6ull, 18ull})
        ipa_perf_write(ring, IPA_GUEST, 131, now, now, 20, key,
                       (stage << 32) | (key * 4), 0);
      for (uint64_t stage : {5ull, 11ull})
        ipa_perf_write(ring, IPA_GUEST, 132, now, now + 1, 20, key,
                       (stage << 32) | (key * 4), 0);
    }
    // Saturate the existing 64/s loading breadcrumb admission lane.
    for (unsigned call = 0; call < 80; ++call)
      if (ipa_perf_admit(ring, 38, now, 64))
        ipa_perf_write(ring, IPA_GUEST, 133, now, now, 30, call,
                       service_generation, (uint64_t{1} << 32) | 31);
    // Background PCM cumulative counters are retained alongside swaps and IPC.
    for (uint64_t event : {101ull, 102ull, 117ull, 128ull, 129ull, 135ull, 136ull})
      ipa_perf_write(ring, IPA_GUEST, event, now, now, 600, second, 0, 0);
    for (unsigned frame = 0; frame < 500; ++frame)
      ipa_perf_write(ring, IPA_GPU, 63, now, now, 19, frame, 0, 0);
  }
  assert(ring->cursor[IPA_GPU] > ipa_perf_slots[IPA_GPU]);
  assert(ring->cursor[IPA_GUEST] - guest_before >= 325 * (30 * 8 + 64 + 7));
  assert(ring->cursor[IPA_GUEST] - guest_before <= 325 * (30 * 8 + 64 + 7 + 10));
  assert(ring->cursor[IPA_GUEST] - ipc_first < ipa_perf_slots[IPA_GUEST]);
  assert(ring->cursor[IPA_SUMMARY] >= 324);
  assert(ring->cursor[IPA_IDENTITY] == mappings + 3);
  assert(identity[mappings].event == 60 && identity[mappings + 2].event == 62);
  assert(identity[mappings + 2].source == 19);
  assert(meta[1].event == 12 && meta[1].a == 1 && meta[1].b == 1);
  assert(meta[2].event == 12 && meta[2].a == 2 && meta[2].b == 1);
  assert(meta[2].begin - meta[1].begin == 2000000000);
  for (uint64_t offset = 0; offset < 5; ++offset) {
    const auto& item = guest[(ipc_first + offset) % ipa_perf_slots[IPA_GUEST]];
    assert(item.sequence == ipc_first + offset + 1);
    assert(item.event == (offset == 4 ? 134u : 133u));
    assert(item.a == reply_generation);
  }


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
