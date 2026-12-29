// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../overlay/kernel/pthread_reg_wire.h"
#include <cassert>
#include <cstdint>
#include <cstdio>

int main() {
  using namespace idroid::pthread_reg_wire;
  static_assert(kQos == 16 && kStackHint == 36 && kMutexPolicy == 44 && kMinimum == 48);
  uint8_t packet[60];
  for (auto& c : packet) c = 0xab;
  constexpr uint64_t qos = 0x0011223344556677ull;
  constexpr uint64_t hint = 0x16f000000ull;
  fill(packet, qos, hint);
  uint64_t got_qos = 0, got_hint = 0;
  uint32_t policy = UINT32_MAX;
  memcpy(&got_qos, packet + kQos, 8);
  memcpy(&got_hint, packet + kStackHint, 8);
  memcpy(&policy, packet + kMutexPolicy, 4);
  assert(got_qos == qos && got_hint == hint && policy == 0);
  for (size_t i = 0; i < sizeof(packet); ++i) {
    if (i >= kQos && i < kQos + 8) continue;
    if (i >= kStackHint && i < kStackHint + 8) continue;
    if (i >= kMutexPolicy && i < kMutexPolicy + 4) continue;
    assert(packet[i] == 0xab);
  }
  puts("packed pthread QoS/hint/default mutex policy offsets passed");
}
