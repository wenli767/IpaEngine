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

// Fixed-capacity provenance, guarded by the existing ISA code lock. A partial
// unmap or incompatible protection change drops the entire affected pair.
struct Table {
  struct Origin { uint64_t base, len, token; };
  struct Pair { uint64_t exec, write, len; };
  Origin origins[32]{};
  Pair pairs[32]{};
  uint64_t next = 0;

  uint64_t origin(uint64_t at, uint64_t len) const {
    for (const auto& o : origins)
      if (o.token && contains(o.base, o.len, at, len)) return o.token;
    return 0;
  }
  void added(uint64_t at, uint64_t len) {
    if (!len || at > UINT64_MAX - len) return;
    forget(at, len);
    for (auto& o : origins) if (!o.token) {
      if (!++next) ++next;
      o = {at, len, next};
      return;
    }
  }
  static bool exec_prot(int prot) {
    return (prot & (PROT_READ | PROT_EXEC)) == (PROT_READ | PROT_EXEC);
  }
  static bool write_prot(int prot) {
    return (prot & (PROT_READ | PROT_WRITE | PROT_EXEC)) == (PROT_READ | PROT_WRITE);
  }
  bool shared_alias(uint64_t token, uint64_t src, uint64_t dst, uint64_t len,
                    int src_prot, int dst_prot) {
    if (!token || origin(src, len) != token || !len ||
        src > UINT64_MAX - len || dst > UINT64_MAX - len || overlap(src, len, dst, len)) return false;
    Pair p{};
    if (exec_prot(src_prot) && write_prot(dst_prot)) p = {src, dst, len};
    else return false;
    for (auto& q : pairs) {
      if (q.len && (overlap(q.exec, q.len, dst, len) || overlap(q.write, q.len, dst, len)))
        return false;
    }
    for (auto& q : pairs) if (!q.len) { q = p; return true; }
    return false;
  }
  uint64_t alias(uint64_t pc) const {
    if (pc & 3) return 0;
    for (const auto& p : pairs)
      if (contains(p.exec, p.len, pc, 4)) return p.write + (pc - p.exec);
    return 0;
  }
  void forget(uint64_t addr, uint64_t len) {
    for (auto& p : pairs)
      if (overlap(addr, len, p.exec, p.len) || overlap(addr, len, p.write, p.len)) p = {};
    for (auto& o : origins)
      if (overlap(addr, len, o.base, o.len)) o = {};
  }
  void protect(uint64_t addr, uint64_t len, int prot) {
    for (auto& o : origins) if (o.token && overlap(addr, len, o.base, o.len)) {
      if (!++next) ++next;
      o.token = next;
    }
    for (auto& p : pairs)
      if ((!exec_prot(prot) && overlap(addr, len, p.exec, p.len)) ||
          (!write_prot(prot) && overlap(addr, len, p.write, p.len))) p = {};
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
void jit_protect(uint64_t addr, uint64_t len, int prot);
}
