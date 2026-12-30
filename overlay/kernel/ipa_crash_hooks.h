// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include "ipa_crash_snapshot.h"

namespace idroid::proc {
// Exposes the already shared Proc slot to the native signal dispatcher.
// Both calls are bounded and use only preallocated, lock-free atomics.
crash_snapshot::Ticket crash_enter(int sig, int code, uint64_t pc, uint64_t lr,
                                  uint64_t sp, uint64_t address) noexcept;
void crash_finish(crash_snapshot::Ticket, crash_snapshot::Stage) noexcept;
}  // namespace idroid::proc
