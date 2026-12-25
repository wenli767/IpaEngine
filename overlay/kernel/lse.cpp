// SPDX-License-Identifier: GPL-3.0-or-later

#include "lse.h"

#include "pacga.h"

namespace idroid::lse {
namespace {

// ---- A64 encodings (Arm ARM, C6) ---------------------------------------------------------
// x: 1 for the 64-bit form, 0 for the 32-bit one.
constexpr uint32_t kSp = 31, kZr = 31;
constexpr uint32_t kRedZone = 128;

uint32_t rrr(uint32_t op, uint32_t x, uint32_t d, uint32_t n, uint32_t m) {
  return op | x << 31 | m << 16 | n << 5 | d;
}
constexpr uint32_t kAdd = 0x0b000000u, kBic = 0x0a200000u, kEor = 0x4a000000u, kOrr = 0x2a000000u;
uint32_t mov(uint32_t d, uint32_t m) { return rrr(kOrr, 1, d, kZr, m); }

uint32_t ldxr(uint32_t size, bool acquire, uint32_t t, uint32_t n) {
  return size << 30 | 0x085f7c00u | (acquire ? 1u << 15 : 0) | n << 5 | t;
}
uint32_t stxr(uint32_t size, bool release, uint32_t s, uint32_t t, uint32_t n) {
  return size << 30 | 0x08007c00u | s << 16 | (release ? 1u << 15 : 0) | n << 5 | t;
}
uint32_t ldxp(uint32_t x, bool acquire, uint32_t t, uint32_t t2, uint32_t n) {
  return 0x887f0000u | x << 30 | (acquire ? 1u << 15 : 0) | t2 << 10 | n << 5 | t;
}
uint32_t stxp(uint32_t x, bool release, uint32_t s, uint32_t t, uint32_t t2, uint32_t n) {
  return 0x88200000u | x << 30 | s << 16 | (release ? 1u << 15 : 0) | t2 << 10 | n << 5 | t;
}
// words: how far ahead (or, negative, back).
uint32_t cbnz(uint32_t x, uint32_t t, int words) {
  return 0x35000000u | x << 31 | (static_cast<uint32_t>(words) & 0x7ffffu) << 5 | t;
}
uint32_t b(int words) { return 0x14000000u | (static_cast<uint32_t>(words) & 0x03ffffffu); }

// Registers for the stub's own use: none that the instruction reads or writes, nor x18.
struct Scratch {
  uint32_t taken;
  uint32_t regs[6];
  int count = 0;

  uint32_t get() {
    uint32_t r = 0;
    while (taken >> r & 1) ++r;
    taken |= 1u << r;
    return regs[count++] = r;
  }
};

struct Code {
  uint32_t* w;
  int n = 0;
  void operator()(uint32_t insn) { w[n++] = insn; }
};

// The saved registers lie under the red zone, in pairs, at the new stack pointer.
uint32_t frame_bytes(const Scratch& s) { return kRedZone + static_cast<uint32_t>((s.count + 1) / 2) * 16; }

void save(Code& c, const Scratch& s) {
  const auto second = [&](int i) { return i + 1 < s.count ? s.regs[i + 1] : kZr; };
  // stp a, b, [sp, #-frame]!
  c(0xa9800000u | ((0u - frame_bytes(s) / 8) & 0x7f) << 15 | second(0) << 10 | kSp << 5 | s.regs[0]);
  for (int i = 2; i < s.count; i += 2)
    c(0xa9000000u | static_cast<uint32_t>(i) << 15 | second(i) << 10 | kSp << 5 | s.regs[i]);
}

void restore(Code& c, const Scratch& s) {
  const auto second = [&](int i) { return i + 1 < s.count ? s.regs[i + 1] : kZr; };
  for (int i = 2; i < s.count; i += 2)
    c(0xa9400000u | static_cast<uint32_t>(i) << 15 | second(i) << 10 | kSp << 5 | s.regs[i]);
  // ldp a, b, [sp], #frame
  c(0xa8c00000u | (frame_bytes(s) / 8) << 15 | second(0) << 10 | kSp << 5 | s.regs[0]);
}

// The address register: Xn itself, or a copy of the stack pointer as it was at the site.
uint32_t base(Code& c, const Scratch& s, uint32_t rn, uint32_t copy) {
  if (rn != kSp) return rn;
  c(0x910003e0u | frame_bytes(s) << 10 | copy);  // add copy, sp, #frame
  return copy;
}

// LD<op> and SWP.
void emit_op(Code& c, uint32_t insn) {
  const uint32_t size = insn >> 30, x = size == 3;
  const uint32_t rs = insn >> 16 & 31, rn = insn >> 5 & 31, rt = insn & 31, opc = insn >> 12 & 7;
  const bool acquire = insn >> 23 & 1, release = insn >> 22 & 1, swap = is_swp(insn);
  const bool compares = !swap && opc >= 4, is_signed = opc < 6;

  Scratch s{1u << rs | 1u << rt | 1u << rn | 1u << 18, {}};
  // The value read goes where the instruction puts it, unless that is still needed.
  const bool direct = rt != kZr && rt != rs && rt != rn;
  const uint32_t status = s.get(), next = swap ? rs : s.get(), old = direct ? rt : s.get();
  const uint32_t copy = rn == kSp ? s.get() : 0, flags = compares ? s.get() : 0;

  save(c, s);
  const uint32_t at = base(c, s, rn, copy);
  if (compares) c(0xd53b4200u | flags);  // mrs flags, nzcv
  const int loop = c.n;
  c(ldxr(size, acquire, old, at));
  if (compares) {
    // SMAX, SMIN, UMAX, UMIN: old stays where it is greater, less, higher, lower.
    constexpr uint32_t kKeep[4] = {12, 11, 8, 3};  // GT, LT, HI, LO
    uint32_t left = old;
    if (is_signed && size < 2) {  // sxtb/sxth status, old
      c((size ? 0x13003c00u : 0x13001c00u) | old << 5 | status);
      left = status;
    }
    // cmp left, rs, <extend>: of rs, only the bytes the instruction has.
    const uint32_t extend = size | (is_signed && size < 2 ? 4u : 0u);
    c(0x6b20001fu | x << 31 | rs << 16 | extend << 13 | left << 5);
    c(0x1a800000u | x << 31 | rs << 16 | kKeep[opc - 4] << 12 | old << 5 | next);  // csel
  } else if (!swap) {
    constexpr uint32_t kOps[4] = {kAdd, kBic, kEor, kOrr};
    c(rrr(kOps[opc], x, next, old, rs));
  }
  c(stxr(size, release, status, next, at));
  c(cbnz(0, status, loop - c.n));
  if (compares) c(0xd51b4200u | flags);  // msr nzcv, flags
  if (!direct && rt != kZr) c(mov(rt, old));
  restore(c, s);
}

void emit_cas(Code& c, uint32_t insn) {
  const uint32_t size = insn >> 30, x = size == 3;
  const uint32_t rs = insn >> 16 & 31, rn = insn >> 5 & 31, rt = insn & 31;
  const bool acquire = insn >> 22 & 1, release = insn >> 15 & 1;

  Scratch s{1u << rs | 1u << rt | 1u << rn | 1u << 18, {}};
  const uint32_t old = s.get(), t = s.get(), copy = rn == kSp ? s.get() : 0;

  save(c, s);
  const uint32_t at = base(c, s, rn, copy);
  const int loop = c.n;
  c(ldxr(size, acquire, old, at));
  c(rrr(kEor, x, t, old, rs));
  if (size < 2) c((size ? 0x53003c00u : 0x53001c00u) | t << 5 | t);  // uxtb/uxth
  c(cbnz(x, t, 3));
  c(stxr(size, release, t, rt, at));
  c(cbnz(0, t, loop - c.n));
  if (rs != kZr) c(mov(rs, old));
  restore(c, s);
}

void emit_casp(Code& c, uint32_t insn) {
  const uint32_t x = insn >> 30 & 1;
  const uint32_t rs = insn >> 16 & 31, rn = insn >> 5 & 31, rt = insn & 31;
  const bool acquire = insn >> 22 & 1, release = insn >> 15 & 1;

  Scratch s{3u << rs | 3u << rt | 1u << rn | 1u << 18, {}};
  const uint32_t lo = s.get(), hi = s.get(), t = s.get(), t2 = s.get(), copy = rn == kSp ? s.get() : 0;

  save(c, s);
  const uint32_t at = base(c, s, rn, copy);
  const int loop = c.n;
  c(ldxp(x, acquire, lo, hi, at));
  c(rrr(kEor, x, t, lo, rs));
  c(rrr(kEor, x, t2, hi, rs + 1));
  c(rrr(kOrr, x, t, t, t2));
  c(cbnz(x, t, 4));
  c(stxp(x, release, t, rt, rt + 1, at));
  c(cbnz(0, t, loop - c.n));
  c(b(3));
  // Not equal: the two halves were read at once only if a store of them succeeds.
  c(stxp(x, release, t, lo, hi, at));
  c(cbnz(0, t, loop - c.n));
  c(mov(rs, lo));
  if (rs + 1 != kZr) c(mov(rs + 1, hi));
  restore(c, s);
}

}  // namespace

size_t emit_stub(uint32_t* out, uint64_t at, uint64_t site, uint32_t insn) {
  Code c{out};
  if (is_casp(insn)) emit_casp(c, insn);
  else if (is_cas(insn)) emit_cas(c, insn);
  else if (is_ld_op(insn) || is_swp(insn)) emit_op(c, insn);
  else return 0;
  if (!pacga::encode_b(at + static_cast<uint64_t>(c.n) * 4, site + 4, &out[c.n])) return 0;
  return static_cast<size_t>(c.n + 1) * 4;
}

}  // namespace idroid::lse
