// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A bounded crash-context handoff in the already shared guest process table.
// Signal entry writes *only* preallocated lock-free words. The surviving parent
// interprets the snapshot after waitid confirms the child's death. No heap,
// file I/O, mutex or guest address dereference occurs in the signal handler.
#include <atomic>
#include <cstdint>

namespace idroid::crash_snapshot {

enum Stage : uint64_t {
  kEmpty = 0, kWriting = 1, kEntered = 2, kResolved = 3,
  kGuestDelivered = 4, kHostTerminal = 5, kGuestTerminal = 6
};
inline constexpr unsigned kSlots = 4;
inline constexpr uint64_t kStageMask = 7;

struct Slot {
  std::atomic<uint64_t> state{0}, pc{0}, lr{0}, sp{0}, address{0};
  std::atomic<uint64_t> info{0}, thread{0}, owner{0}, image{0};
};
struct Journal {
  std::atomic<uint64_t> cursor{0}, lost{0};
  Slot slots[kSlots]{};
};
struct Ticket {
  Slot* slot = nullptr;
  uint64_t sequence = 0;
};
struct Snapshot {
  uint64_t sequence = 0, stage = 0, pc = 0, lr = 0, sp = 0;
  uint64_t address = 0, info = 0, thread = 0, owner = 0, image = 0;
  uint64_t lost = 0;
};

static_assert(std::atomic<uint64_t>::is_always_lock_free,
              "Signal-context journal requires lock-free 64-bit atomics");

// Exec is serialized after the old guest image has been torn down.
inline void reset(Journal* journal) noexcept {
  if (!journal) return;
  for (Slot& slot : journal->slots)
    slot.state.store(0, std::memory_order_release);
  journal->cursor.store(0, std::memory_order_release);
  journal->lost.store(0, std::memory_order_release);
}


// No lock acquisition, allocation, syscalls, timestamps or memory reads beyond
// caller-provided context and the pre-mapped journal. A terminal slot is never
// reused. A saturated or interrupted journal explicitly counts lost contexts.
inline Ticket enter(Journal* journal, uint32_t sig, int code, uint64_t pc,
                    uint64_t lr, uint64_t sp, uint64_t address,
                    uint64_t thread, uint64_t owner, uint64_t image) noexcept {
  if (!journal) return {};
  const uint64_t seq = journal->cursor.fetch_add(1, std::memory_order_relaxed) + 1;
  for (unsigned attempt = 0; attempt < kSlots; ++attempt) {
    Slot& slot = journal->slots[(seq + attempt) % kSlots];
    uint64_t old = slot.state.load(std::memory_order_acquire);
    uint64_t stage = old & kStageMask;
    if (stage == kWriting || stage == kEntered ||
        stage == kHostTerminal || stage == kGuestTerminal) continue;
    const uint64_t writing = (seq << 3) | kWriting;
    if (!slot.state.compare_exchange_strong(old, writing, std::memory_order_acq_rel,
                                             std::memory_order_relaxed)) continue;
    slot.pc.store(pc, std::memory_order_relaxed);
    slot.lr.store(lr, std::memory_order_relaxed);
    slot.sp.store(sp, std::memory_order_relaxed);
    slot.address.store(address, std::memory_order_relaxed);
    slot.info.store((static_cast<uint64_t>(sig) << 32) |
                    static_cast<uint32_t>(code), std::memory_order_relaxed);
    slot.thread.store(thread, std::memory_order_relaxed);
    slot.owner.store(owner, std::memory_order_relaxed);
    slot.image.store(image, std::memory_order_relaxed);
    slot.state.store((seq << 3) | kEntered, std::memory_order_release);
    return {&slot, seq};
  }
  journal->lost.fetch_add(1, std::memory_order_relaxed);
  return {};
}

inline void finish(Ticket ticket, Stage stage) noexcept {
  if (!ticket.slot || stage == kWriting || stage == kEmpty) return;
  uint64_t expected = (ticket.sequence << 3) | kEntered;
  ticket.slot->state.compare_exchange_strong(expected, (ticket.sequence << 3) | stage,
                                             std::memory_order_release,
                                             std::memory_order_relaxed);
}

// Called only by the surviving parent or a controlled test, never in the
// fatal handler. An incomplete writer is not a valid instruction snapshot.
inline Snapshot latest(const Journal* journal) noexcept {
  Snapshot result{};
  if (!journal) return result;
  for (const Slot& slot : journal->slots) {
    const uint64_t first = slot.state.load(std::memory_order_acquire);
    const uint64_t stage = first & kStageMask, sequence = first >> 3;
    if (!sequence || stage == kWriting || stage == kEmpty) continue;
    Snapshot one{};
    one.sequence = sequence;
    one.stage = stage;
    one.pc = slot.pc.load(std::memory_order_relaxed);
    one.lr = slot.lr.load(std::memory_order_relaxed);
    one.sp = slot.sp.load(std::memory_order_relaxed);
    one.address = slot.address.load(std::memory_order_relaxed);
    one.info = slot.info.load(std::memory_order_relaxed);
    one.thread = slot.thread.load(std::memory_order_relaxed);
    one.owner = slot.owner.load(std::memory_order_relaxed);
    one.image = slot.image.load(std::memory_order_relaxed);
    if (first != slot.state.load(std::memory_order_acquire)) continue;
    if (one.sequence > result.sequence) result = one;
  }
  result.lost = journal->lost.load(std::memory_order_acquire);
  return result;
}

}  // namespace idroid::crash_snapshot
