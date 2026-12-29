// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstring>

// The 60-byte Darwin libpthread registration packet is packed, not a native
// C++ struct. See XNU kernel bsdthread_register ABI and iDroid upstream #4779.
// The original 40/48 offsets caused a fair-share default mutex and distant
// worker stacks on iOS 27, slowing cold launch and concurrent guest work.
namespace idroid::pthread_reg_wire {
inline constexpr size_t kQos = 16;
inline constexpr size_t kStackHint = 36;
inline constexpr size_t kMutexPolicy = 44;
inline constexpr size_t kMinimum = 48;
inline void fill(uint8_t* out, uint64_t main_qos, uint64_t hint, uint32_t policy = 0) {
  memcpy(out + kQos, &main_qos, sizeof main_qos);
  memcpy(out + kStackHint, &hint, sizeof hint);
  memcpy(out + kMutexPolicy, &policy, sizeof policy);
}
} // namespace idroid::pthread_reg_wire
