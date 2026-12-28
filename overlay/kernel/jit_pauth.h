// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <sys/mman.h>
#include "plain_forms.h"

namespace idroid::jit_pauth {

// Only authenticated returns and branches. The pinned emulator already
// implements these as ordinary returns/branches on hosts without address PAuth.
inline uint32_t replacement(uint32_t w) {
  const uint32_t branch = w & 0xffdff800u;
  if (w == 0xd65f0bffu || w == 0xd65f0fffu ||
      (((w >> 5) & 31) != 31 && (branch == 0xd71f0800u ||
       (branch == 0xd61f0800u && (w & 31) == 31))))
    return plain_forms::plain_form(w, {true, false, false});
  return 0;
}
inline bool plain_branch(uint32_t w) {
  return w == 0xd65f03c0u || (w & 0xffdffc1fu) == 0xd61f0000u;
}

inline bool contains(uint64_t lo, uint64_t len, uint64_t at, uint64_t n) {
  return n && len >= n && at >= lo && at - lo <= len - n;
}
inline bool overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
  return n && m && (a <= b ? b - a < n : a - b < m);
}

// Track the actual shared backing independently of its current protection.
struct Table {
  struct Origin { uint64_t base, len, token, pending; };
  struct Pair { uint64_t exec, write, len, pending; int ep, wp; unsigned sides; };
  Origin origins[32]{};
  Pair pairs[32]{};
  uint64_t next = 0;

  uint64_t generation() { if (!++next) ++next; return next; }
  uint64_t origin(uint64_t at, uint64_t len) const {
    for (const auto& o : origins)
      if (o.token && !o.pending && contains(o.base, o.len, at, len)) return o.token;
    return 0;
  }
  bool insert(uint64_t at, uint64_t len) {
    if (!len || at > UINT64_MAX - len) return false;
    for (auto& o : origins) if (!o.token) {
      o = {at, len, generation(), 0}; return true;
    }
    return false;
  }
  bool added(uint64_t at, uint64_t len) {
    if (!len || at > UINT64_MAX - len) return false;
    forget(at, len);
    return insert(at, len);
  }
  static bool exec_prot(int prot) { return prot == (PROT_READ | PROT_EXEC); }
  static bool write_prot(int prot) { return prot == (PROT_READ | PROT_WRITE); }
  static bool ready(const Pair& p) {
    return p.len && !p.pending && exec_prot(p.ep) && write_prot(p.wp);
  }
  // The original mapping can be RWX and the new alias initially inherits RWX.
  // Retain their relationship, but do not allow writes until both successful
  // host protection changes have been observed.
  bool shared_alias(uint64_t token, uint64_t src, uint64_t dst, uint64_t len,
                    int src_prot, int dst_prot) {
    if (!token || origin(src, len) != token || !len ||
        src > UINT64_MAX - len || dst > UINT64_MAX - len || overlap(src, len, dst, len)) return false;
    if (!(src_prot & PROT_EXEC) || !(src_prot & PROT_READ) ||
        !(dst_prot & PROT_READ)) return false;
    for (auto& q : pairs)
      if (q.len && (overlap(q.exec, q.len, dst, len) || overlap(q.write, q.len, dst, len) ||
                    overlap(q.exec, q.len, src, len) || overlap(q.write, q.len, src, len))) return false;
    for (auto& q : pairs) if (!q.len) {
      q = {src, dst, len, 0, src_prot, dst_prot, 0}; return true;
    }
    return false;
  }
  uint64_t alias(uint64_t pc) const {
    if (pc & 3) return 0;
    for (const auto& p : pairs)
      if (ready(p) && contains(p.exec, p.len, pc, 4)) return p.write + (pc - p.exec);
    return 0;
  }
  unsigned state(uint64_t pc) const {
    for (const auto& p : pairs)
      if (contains(p.exec, p.len, pc, 4)) return ready(p) ? 3 : 2;
    for (const auto& o : origins)
      if (o.token && contains(o.base, o.len, pc, 4)) return 1;
    return 0;
  }
  void forget(uint64_t addr, uint64_t len) {
    if (!len || addr > UINT64_MAX - len) return;
    for (auto& p : pairs)
      if (overlap(addr, len, p.exec, p.len) || overlap(addr, len, p.write, p.len)) p = {};
    // WebKit installs guard pages with MAP_FIXED at both ends of the initial
    // JIT reservation. Preserve only untouched fragments, with fresh tokens.
    for (auto& o : origins) if (o.token && overlap(addr, len, o.base, o.len)) {
      Origin old = o; o = {};
      if (old.pending) continue; // no provenance while a protection change is in flight
      if (addr > old.base) insert(old.base, addr - old.base);
      if (addr + len < old.base + old.len)
        insert(addr + len, old.base + old.len - (addr + len));
    }
  }
  uint64_t begin_protect(uint64_t addr, uint64_t len) {
    if (!len) return 0;
    const uint64_t ticket = generation();
    for (auto& o : origins) if (o.token && overlap(addr, len, o.base, o.len)) {
      if (o.pending) { o = {}; continue; }
      o.token = generation(); o.pending = ticket;
    }
    for (auto& p : pairs) if (p.len) {
      const bool e = overlap(addr, len, p.exec, p.len), w = overlap(addr, len, p.write, p.len);
      if (!e && !w) continue;
      // Concurrent or partial changes invalidate instead of guessing.
      if (p.pending || (e && !contains(addr,len,p.exec,p.len)) ||
          (w && !contains(addr,len,p.write,p.len))) { p = {}; continue; }
      p.pending = ticket; p.sides = (e ? 1u : 0u) | (w ? 2u : 0u);
    }
    return ticket;
  }
  unsigned end_protect(uint64_t ticket, int prot, bool success) {
    if (!ticket) return 0;
    for (auto& o : origins) if (o.token && o.pending == ticket) {
      if (!success) o = {};
      else { o.token = generation(); o.pending = 0; }
    }
    unsigned activated = 0;
    for (auto& p : pairs) if (p.len && p.pending == ticket) {
      if (!success) { p = {}; continue; }
      if (p.sides & 1) p.ep = prot;
      if (p.sides & 2) p.wp = prot;
      p.pending = 0; p.sides = 0;
      if (ready(p)) ++activated;
    }
    return activated;
  }
};

// No remapping or permission changes: atomically replace one aligned word via
// the verified writable alias. A competing JIT update wins if the word changed.
inline bool replace_word(uint32_t* rw, uint32_t original, uint32_t plain) {
  return plain && __atomic_compare_exchange_n(rw, &original, plain, false,
                                              __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

}  // namespace idroid::jit_pauth

namespace idroid::isa_compat {
void note_jit(uint64_t addr, uint64_t len);
uint64_t jit_origin(uint64_t src, uint64_t len);
void note_jit_alias(uint64_t token, uint64_t src, uint64_t dst, uint64_t len,
                    int src_prot, int dst_prot);
void jit_unmap(uint64_t addr, uint64_t len);
uint64_t jit_protect_begin(uint64_t addr, uint64_t len);
void jit_protect_end(uint64_t ticket, int prot, bool success);
struct JitProtectChange {
  uint64_t ticket;
  int prot;
  bool succeeded = false;
  JitProtectChange(uint64_t addr, uint64_t len, int p)
      : ticket(jit_protect_begin(addr, len)), prot(p) {}
  ~JitProtectChange() { if (ticket) jit_protect_end(ticket, prot, succeeded); }
};
}
