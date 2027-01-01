// SPDX-License-Identifier: GPL-3.0-or-later

// Which of the guest's pages are private anonymous memory as vm_allocate made it: readable, writable
// and shared with nobody. memobj::make_entry (mach_make_memory_entry) asks here before it reads
// /proc/self/maps, whose text up to the address the host writes out each time.
//
// A mark has the rule of region_notes.h: whatever changes the memory, its protection or its mapping
// takes the mark away first. Where a page has none, the host's map answers.
#pragma once

#include <atomic>
#include <cstdint>

#include "region_notes.h"
#include "vm.h"

namespace idroid::memobj {

class PlainPages {
 public:
  // [lo, hi), whole pages, was just made.
  void add(uint64_t lo, uint64_t hi) {
    if (!clip(&lo, &hi)) return;
    // The marks' bounds first, for a forget() that runs meanwhile.
    for (uint64_t v = not_lo_.load(); ~lo > v && !not_lo_.compare_exchange_weak(v, ~lo);) {}
    for (uint64_t v = hi_.load(); hi > v && !hi_.compare_exchange_weak(v, hi);) {}
    each(lo, hi, [&](std::atomic<uint64_t>& w, uint64_t mask) {
      w.fetch_or(mask, std::memory_order_release);
      return true;
    });
  }
  // [lo, hi) goes, or becomes something else.
  void forget(uint64_t lo, uint64_t hi) {
    if (!clip(&lo, &hi)) return;
    const uint64_t from = ~not_lo_.load(), to = hi_.load();
    if (lo < from) lo = from;
    if (hi > to) hi = to;
    if (lo >= hi) return;
    each(lo, hi, [&](std::atomic<uint64_t>& w, uint64_t mask) {
      if (w.load(std::memory_order_relaxed) & mask) w.fetch_and(~mask, std::memory_order_acq_rel);
      return true;
    });
  }
  // Is all of [lo, hi) marked?
  bool all(uint64_t lo, uint64_t hi) const {
    const uint64_t a = lo, b = hi;
    if (!clip(&lo, &hi) || lo != a || hi != b) return false;
    return each(lo, hi, [&](const std::atomic<uint64_t>& w, uint64_t mask) {
      return (w.load(std::memory_order_acquire) & mask) == mask;
    });
  }

 private:
  static constexpr uint64_t kPages = (vm::kGuestHiMax - vm::kGuestLo) / vm::kPage;

  // The part of [lo, hi) the marks are for, out to whole pages. False: none.
  static bool clip(uint64_t* lo, uint64_t* hi) {
    if (*lo < vm::kGuestLo) *lo = vm::kGuestLo;
    if (*hi > vm::kGuestHiMax) *hi = vm::kGuestHiMax;
    if (*lo >= *hi) return false;
    *lo = vm::round_down(*lo);
    *hi = vm::round_up(*hi);
    return true;
  }
  // Goes over the words of [lo, hi), each with its pages' bits, until visit says false.
  template <typename Visit>
  bool each(uint64_t lo, uint64_t hi, Visit visit) const {
    uint64_t p = (lo - vm::kGuestLo) / vm::kPage;
    const uint64_t end = (hi - vm::kGuestLo) / vm::kPage;
    while (p < end) {
      const uint64_t bit = p & 63, n = 64 - bit < end - p ? 64 - bit : end - p;
      if (!visit(bits_[p >> 6], (n == 64 ? ~0ull : (1ull << n) - 1) << bit)) return false;
      p += n;
    }
    return true;
  }

  mutable std::atomic<uint64_t> bits_[kPages / 64 + 1] = {};
  // No mark is outside [~not_lo_, hi_). All zero at the start, for the marks to take no room in the file.
  std::atomic<uint64_t> not_lo_{0}, hi_{0};
};

inline PlainPages g_plain;

// The notes of region_notes.h, whose callers also take the marks away.
class Notes : public RegionNotes {
 public:
  void forget(uint64_t lo, uint64_t hi) {
    g_plain.forget(lo, hi);
    RegionNotes::forget(lo, hi);
  }
  void reset(bool keep) {
    if (!keep) g_plain.forget(vm::kGuestLo, vm::kGuestHiMax);
    RegionNotes::reset(keep);
  }
};

}  // namespace idroid::memobj
