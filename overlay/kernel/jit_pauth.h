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
  // A successful guest MAP_JIT request with current RWX proves the initial
  // maximum includes all three rights. Host VMA permissions alone do not.
  struct Origin { uint64_t base, len, token, pending; int initial_max; };
  struct Pair {
    uint64_t exec, write, len, pending;
    int ep, wp;
    unsigned sides;
    int em, wm;  // Guest maximum rights, independently of current permissions.
    uint64_t id; // Invalidated when this address is reused or the pair is replaced.
  };
  struct Ceiling { uint64_t base, len; int max; };
  struct MaxRequest {
    uint64_t exec, write, len, id;
    int old_current, other_current, old_max, requested;
    unsigned side;
  };
  Origin origins[32]{};
  Pair pairs[32]{};
  Ceiling ceilings[64]{};
  uint64_t next = 0;

  uint64_t generation() { if (!++next) ++next; return next; }
  uint64_t origin(uint64_t at, uint64_t len) const {
    for (const auto& o : origins)
      if (o.token && !o.pending && contains(o.base, o.len, at, len)) return o.token;
    return 0;
  }
  bool insert(uint64_t at, uint64_t len, int proven_max = 0) {
    if (!len || at > UINT64_MAX - len) return false;
    for (auto& o : origins) if (!o.token) {
      o = {at, len, generation(), 0, proven_max}; return true;
    }
    return false;
  }
  bool added(uint64_t at, uint64_t len, int mapped_current = 0) {
    if (!len || at > UINT64_MAX - len) return false;
    forget(at, len);
    // Only a successful guest request for RWX establishes a complete maximum.
    const int proof = mapped_current == (PROT_READ | PROT_WRITE | PROT_EXEC)
        ? mapped_current : 0;
    return insert(at, len, proof);
  }
  static bool exec_prot(int prot) { return prot == (PROT_READ | PROT_EXEC); }
  static bool write_prot(int prot) { return prot == (PROT_READ | PROT_WRITE); }
  static bool ready(const Pair& p) {
    return p.len && !p.pending && exec_prot(p.ep) && write_prot(p.wp) &&
           p.em == (PROT_READ | PROT_EXEC) && p.wm == (PROT_READ | PROT_WRITE);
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
    int proven_max = 0;
    for (const auto& o : origins)
      if (o.token == token && contains(o.base, o.len, src, len)) {
        proven_max = o.initial_max;
        break;
      }
    for (auto& q : pairs) if (!q.len) {
      q = {src, dst, len, 0, src_prot, dst_prot, 0, proven_max, proven_max, generation()};
      return true;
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
  bool insert_ceiling(uint64_t addr, uint64_t len, int max) {
    if (!len || addr > UINT64_MAX - len) return false;
    for (auto& c : ceilings)
      if (c.len && c.base == addr && c.len == len) {
        if (max & ~c.max) return false;
        c.max = max;
        return true;
      }
    for (auto& c : ceilings) if (!c.len) {
      c = {addr, len, max};
      return true;
    }
    return false;
  }
  bool current_allowed(uint64_t addr, uint64_t len, int requested) const {
    if (!len) return true;  // No-op requests must preserve baseline behavior.
    if (addr > UINT64_MAX - len) return false;
    for (const auto& c : ceilings)
      if (c.len && overlap(addr, len, c.base, c.len) && (requested & ~c.max))
        return false;
    return true;
  }
  bool maximum_at(uint64_t at, int* value, uint64_t* lo = nullptr,
                  uint64_t* hi = nullptr) const {
    for (const auto& c : ceilings)
      if (c.len && contains(c.base, c.len, at, 1)) {
        if (value) *value = c.max;
        if (lo) *lo = c.base;
        if (hi) *hi = c.base + c.len;
        return true;
      }
    return false;
  }
  bool ceiling_overlaps(uint64_t addr, uint64_t len) const {
    for (const auto& c : ceilings)
      if (c.len && overlap(addr, len, c.base, c.len)) return true;
    return false;
  }
  // 0: untracked (existing iDroid fallback); 1: eligible; -1: known pair,
  // but the requested range/rights/old maximum are not proven.
  int maximum_request(uint64_t addr, uint64_t len, int requested, MaxRequest* out) const {
    if (!len || addr > UINT64_MAX - len) return -1;
    for (const auto& p : pairs) if (p.len) {
      const bool e = overlap(addr, len, p.exec, p.len);
      const bool w = overlap(addr, len, p.write, p.len);
      if (!e && !w) continue;
      if (p.pending || e == w || requested != (e ? (PROT_READ | PROT_EXEC)
                                                       : (PROT_READ | PROT_WRITE)) ||
          addr != (e ? p.exec : p.write) || len != p.len)
        return -1;
      const int old_max = e ? p.em : p.wm;
      if (!old_max || (requested & ~old_max)) return -1;
      if (out) *out = {p.exec, p.write, p.len, p.id,
                       e ? p.ep : p.wp, e ? p.wp : p.ep,
                       old_max, requested, e ? 1u : 2u};
      return 1;
    }
    return 0;
  }
  // Maximum requests made before alias enrollment defeat initial-max proof:
  // pinned iDroid used to acknowledge them without recording their state.
  void observe_unmatched_maximum(uint64_t addr, uint64_t len) {
    for (auto& o : origins)
      if (o.token && overlap(addr, len, o.base, o.len)) o.initial_max = 0;
  }
  // Reserve ceiling capacity and constrain concurrent current-protection calls
  // BEFORE making the host change. If the host call succeeds but the pair is
  // invalidated, retaining this ceiling prevents a later RWX escalation.
  bool reserve_maximum_ceiling(const MaxRequest& req) {
    const uint64_t at = req.side == 1 ? req.exec : req.write;
    for (const auto& c : ceilings)
      if (c.len && overlap(at, req.len, c.base, c.len) &&
          (c.base != at || c.len != req.len)) return false;
    for (const auto& p : pairs)
      if (p.len && !p.pending && p.id == req.id && p.exec == req.exec &&
          p.write == req.write && p.len == req.len &&
          (req.side == 1 ? p.em : p.wm) == req.old_max)
        return insert_ceiling(at, req.len, req.requested);
    return false;
  }
  // Restore the old ceiling only if the same pair is still pending. If another
  // mutation invalidated the pair, leaving a stricter ceiling is safer.
  void abort_maximum_ceiling(const MaxRequest& req) {
    const uint64_t at = req.side == 1 ? req.exec : req.write;
    for (const auto& p : pairs)
      if (p.len && p.pending && p.id == req.id &&
          p.exec == req.exec && p.write == req.write && p.len == req.len &&
          (req.side == 1 ? p.em : p.wm) == req.old_max) {
        for (auto& c : ceilings)
          if (c.len && c.base == at && c.len == req.len &&
              c.max == req.requested) {
            c.max = req.old_max;
            return;
          }
      }
  }
  // Called only after the matching host mprotect and VMA readback succeeded.
  // A competing remap/protect changes id/pending state and cannot re-arm.
  bool commit_maximum(const MaxRequest& req) {
    for (auto& p : pairs) if (p.len && p.id == req.id &&
                             p.exec == req.exec && p.write == req.write &&
                             p.len == req.len && p.pending &&
                             (p.sides & req.side) == req.side &&
                             (req.side == 1 ? p.em : p.wm) == req.old_max) {
      if (!insert_ceiling(req.side == 1 ? req.exec : req.write, req.len,
                          req.requested)) return false;
      if (req.side == 1) {
        p.em = req.requested;
        // Future remaps of this original source must not reuse its old RWX
        // maximum as proof after a successful narrowing.
        for (auto& o : origins)
          if (o.token && overlap(req.exec, req.len, o.base, o.len))
            o.initial_max &= req.requested;
      } else {
        p.wm = req.requested;
      }
      return true;
    }
    return false;
  }
  // A tentative on_unmap notification must not discard a maximum ceiling:
  // host MAP_FIXED/mremap may fail and leave the old protected mapping alive.
  // Only invoke this after a confirmed replacement or unmap succeeded.
  void mapped_replacement_succeeded(uint64_t addr, uint64_t len) {
    if (!len || addr > UINT64_MAX - len) return;
    // Preserve ceilings on untouched fragments across partial replacement.
    // If the bounded table is full, retain a restrictive old ceiling rather
    // than permit a later escalation through stale guest mapping state.
    for (auto& c : ceilings) if (c.len && overlap(addr, len, c.base, c.len)) {
      Ceiling old = c;
      const uint64_t old_end = old.base + old.len, removed_end = addr + len;
      const bool left = addr > old.base, right = removed_end < old_end;
      if (left && right) {
        bool split = false;
        for (auto& spare : ceilings) if (!spare.len) {
          spare = {removed_end, old_end - removed_end, old.max};
          split = true;
          break;
        }
        if (split) c.len = addr - old.base;
        // No free slot: keep the strict ceiling, including the unmapped hole.
      } else if (left) c.len = addr - old.base;
      else if (right) c = {removed_end, old_end - removed_end, old.max};
      else c = {};
    }
  }
  void forget(uint64_t addr, uint64_t len) {
    if (!len || addr > UINT64_MAX - len) return;
    for (auto& p : pairs)
      if (overlap(addr, len, p.exec, p.len) || overlap(addr, len, p.write, p.len)) p = {};
    // The backing may still exist if the host replacement fails, so preserve
    // the narrowed maximum until the caller confirms the operation succeeded.
    // WebKit installs guard pages with MAP_FIXED at both ends of the initial
    // JIT reservation. Preserve only untouched fragments, with fresh tokens.
    for (auto& o : origins) if (o.token && overlap(addr, len, o.base, o.len)) {
      Origin old = o; o = {};
      if (old.pending) continue; // no provenance while a protection change is in flight
      if (addr > old.base) insert(old.base, addr - old.base, old.initial_max);
      if (addr + len < old.base + old.len)
        insert(addr + len, old.base + old.len - (addr + len), old.initial_max);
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
void note_jit(uint64_t addr, uint64_t len, int guest_prot);
bool jit_maximum_enabled();
bool jit_current_allowed(uint64_t addr, uint64_t len, int prot);
int jit_maximum_protect(uint64_t addr, uint64_t len, int requested_max);
bool jit_maximum_at(uint64_t addr, int* max, uint64_t* lo = nullptr, uint64_t* hi = nullptr);
bool jit_ceiling_overlaps(uint64_t addr, uint64_t len);
uint64_t jit_origin(uint64_t src, uint64_t len);
void note_jit_alias(uint64_t token, uint64_t src, uint64_t dst, uint64_t len,
                    int src_prot, int dst_prot);
void jit_unmap(uint64_t addr, uint64_t len);
void jit_mapping_replaced(uint64_t addr, uint64_t len);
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
