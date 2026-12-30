// SPDX-License-Identifier: GPL-3.0-or-later
// Host test only: production ipa_perf_write emits the accepted assessment fixture.
#include "ipa_diagnostic.h"
#include "ipa_audio_stats.h"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>

// Minimal host state for the production message and swap emitters.
// The test runner extracts their bodies from the checked-out kernel.
#include "ipa_perf_gpu.h"
namespace fixture {
using namespace idroid;
constexpr unsigned kDead = ~0u, kMaxPorts = 4, R_SEND_ONCE = 2;
constexpr int kMaxTasks = 2;
struct Task { bool used; int pid; uint64_t diagnostic_owner, diagnostic_image, diagnostic_role; };
struct Port { bool used; int recv_task; unsigned gen; };
struct Msg { int sender_pid; unsigned reply_port, dest_right, id; };
struct Swap { uint64_t diagnostic_key; uint32_t id; };
struct State { Task tasks[kMaxTasks]; Port ports[kMaxPorts]; } state;
State* g = &state;
int g_task = 0;
#include "production-probes.inc"

void exercise(ipa_perf_header* ring) {
  g->tasks[0] = {true, 10, 310, 311, 1};
  g->tasks[1] = {true, 20, 320, 321, 7};
  g->ports[1] = {true, 1, 22};
  g->ports[2] = {true, 0, 23};
  auto select_task = [](int n) {
    g_task = n;
    performance::process = g->tasks[n].diagnostic_owner;
    performance::image = g->tasks[n].diagnostic_image;
    performance::wait_role = g->tasks[n].diagnostic_role;
  };
  select_task(1);
  performance::mark(41, 321, 7);
  select_task(0);
  performance::mark(41, 311, 1);
  ipa_perf_mark(ring, IPA_META, 12, 0, 1, 2, 0);
  Msg request{10, 2, 1, 55}, reply{20, 0, R_SEND_ONCE, 56};
  diagnostic_message(&request, true, false, 1);
  auto start = ipa_perf_now();
  select_task(1);
  diagnostic_message(&request, false, false, 1);
  usleep(25000);
  diagnostic_message(&reply, true, false, 2);
  select_task(0);
  // Stand in for the blocking syscall and Android display consumer.
  ipa_perf_write(ring, IPA_GUEST, 134, start, ipa_perf_now(), 310,
                 (uint64_t{23} << 32) | 2, performance::thread_alias(), 1);
  diagnostic_message(&reply, false, false, 2);
  ipa_perf_mark(ring, IPA_META, 12, 0, 2, 2, 0);
  ipa_perf_gpu = ring;
  ipa_gpu_mark(60, 510, 511);
  ipa_perf_mark(ring, IPA_DISPLAY, 85, 512, 0, 511, 0);
  Swap swap{ipa_perf_producer(ring), 88};
  for (unsigned stage : {1, 2, 3, 4}) diagnostic_swap(swap, stage);
  start = ipa_perf_now();
  ipa_gpu_mark(75, 310, 88, uint64_t{3} << 32, 510);
  ipa_gpu_mark(75, 310, 88, uint64_t{4} << 32, 510);
  diagnostic_swap_span(swap, 5, start, ipa_perf_now(), 1);
  diagnostic_swap(swap, 6, 1);
  ipa_gpu_mark(69, 510, 513, 1, 1);
  ipa_gpu_mark(76, 510, 88, 513, (uint64_t{1} << 32) | 1);
  ipa_perf_mark(ring, IPA_DISPLAY, 80, 512, 513, 0, 0);
  ipa_perf_mark(ring, IPA_DISPLAY, 81, 512, 513, 0, 0);
}
}  // namespace fixture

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
  // Independent production speaker/writer and relay events through the
  // same ring. No synthetic AudioTrack is attached to this second speaker.
  using namespace idroid;
  performance::ring = ring;
  performance::process = ipa_perf_identity(ring, 230, 11);
  performance::image = 42;
  performance::sampler_thread = performance::process;
  const auto gen = diagnostic::speaker_open(8);
  if (!gen) return 7;
  const auto epoch = diagnostic::speaker_epoch(8);
  diagnostic::speaker_write(8, gen, epoch, 16, 16, 0, true);
  diagnostic::speaker_write(8, gen, epoch, 384, 384, 0, true);
  diagnostic::speaker_totals(diagnostic::speakers[gen % diagnostic::kAudioEndpoints], gen, ipa_perf_now());
  hostlink::AudioStats relay;
  relay.generation = gen;
  relay.receive(384, 0, false, false);
  relay.totals();
  fixture::exercise(ring);
  if (!std::cin.eof() || msync(memory, IPA_PERF_SIZE, MS_SYNC) != 0) return 6;
  munmap(memory, IPA_PERF_SIZE);
  return 0;
}
