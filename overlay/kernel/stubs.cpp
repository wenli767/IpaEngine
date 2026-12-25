// SPDX-License-Identifier: GPL-3.0-or-later

#include "stubs.h"

#include "pacga.h"

namespace idroid::stubs {

size_t emit(uint32_t* out, uint64_t at, uint64_t site, uint32_t insn) {
  return lse::is_lse(insn) ? lse::emit_stub(out, at, site, insn) : fp16::emit_stub(out, at, site, insn);
}

bool known(uint32_t insn) {
  uint32_t stub[kStubBytes / 4];
  return lse::is_lse(insn) || fp16::emit_stub(stub, 0, 0, insn);
}

void Sites::reset() {
  count_.store(0, std::memory_order_relaxed);
  for (Kept& k : kept_)
    if (k.site) k = {};
  nkept_ = 0;
  rewritten_ = 0;
}

void Sites::reset_images() {
  // The cache's regions come first: they are added when it is mapped, before any image traps.
  int n = 0;
  const int count = regions();
  while (n < count && regions_[n].cache) ++n;
  count_.store(n, std::memory_order_relaxed);
  // Kept sites are found again at their next trap.
  for (Kept& k : kept_)
    if (k.site) k = {};
  nkept_ = 0;
}

bool Sites::add(uint64_t lo, uint64_t hi, bool cache) {
  const int n = regions();
  if (n >= kMaxRegions || lo >= hi) return false;
  Region& r = regions_[n];
  r.lo = lo;
  r.hi = hi;
  r.cache = cache;
  r.used.store(0, std::memory_order_relaxed);
  count_.store(n + 1, std::memory_order_release);
  return true;
}

// The entry of site, or the free one where it would go. Never full: enter() leaves room.
Sites::Kept& Sites::slot(uint64_t site) {
  uint64_t i = (site >> 2) * 0x9e3779b97f4a7c15ull >> 32;
  for (;; ++i) {
    Kept& k = kept_[i & (kMaxKept - 1)];
    if (!k.site || k.site == site) return k;
  }
}

// Writes a stub in a region that reaches the site and back. Returns its address, or 0.
uint64_t Sites::place(uint64_t site, uint32_t insn, bool cache) {
  uint32_t stub[kStubBytes / 4], there;
  for (int i = 0; i < regions(); ++i) {
    Region& r = regions_[i];
    if (r.cache != cache) continue;
    const uint64_t used = r.used.load(std::memory_order_relaxed), at = r.lo + used;
    if (r.hi - at < kStubBytes || !pacga::encode_b(site, at, &there)) continue;
    const size_t size = emit(stub, at, site, insn);
    if (!size) continue;
    if (!hooks_.write(at, stub, size, cache)) return 0;
    r.used.store(used + size, std::memory_order_release);
    return at;
  }
  return 0;
}

uint64_t Sites::enter(uint64_t site, uint32_t insn, bool rewrite, bool cache) {
  // Another thread may have rewritten the site since this one trapped.
  if (*reinterpret_cast<const uint32_t*>(site) != insn) return site;
  if (const uint32_t plain = fp16::plain_form(insn); plain && rewrite && hooks_.write(site, &plain, 4, cache)) {
    ++rewritten_;
    return site;
  }
  Kept& known = slot(site);
  const bool again = known.site && known.insn == insn;
  if (again && !rewrite) return known.stub;
  uint64_t at = again ? known.stub : place(site, insn, cache);
  if (!at && !cache) {
    const uint64_t lo = hooks_.near(site, kNearBytes);
    if (lo && add(lo, lo + kNearBytes, false)) at = place(site, insn, false);
  }
  if (!at) return 0;
  // The stub is written and published before the site: a thread that sees the branch sees both.
  uint32_t branch;
  if (rewrite && pacga::encode_b(site, at, &branch) && hooks_.write(site, &branch, 4, cache)) {
    ++rewritten_;
    return at;
  }
  if (known.site) {  // other code lies there now
    known.insn = insn;
    known.stub = at;
  } else if (nkept_ < kMaxKept * 3 / 4) {
    known = {site, at, insn};
    ++nkept_;
  }
  return at;
}

bool Sites::is_ours(uint64_t site, uint32_t insn) const {
  if (fp16::is_plain(insn)) return true;
  uint64_t to = 0;
  if (!pacga::decode_b(site, insn, &to)) return false;
  const int n = count_.load(std::memory_order_acquire);
  for (int i = 0; i < n; ++i)
    if (to >= regions_[i].lo && to < regions_[i].lo + regions_[i].used.load(std::memory_order_acquire)) return true;
  return false;
}

}  // namespace idroid::stubs
