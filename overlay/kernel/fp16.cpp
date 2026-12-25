// SPDX-License-Identifier: GPL-3.0-or-later

#include "fp16.h"

#include <initializer_list>

#include "pacga.h"

namespace idroid::fp16 {
namespace {

// ---- A64 encodings (Arm ARM, C7) ---------------------------------------------------------
uint32_t dn(uint32_t op, uint32_t d, uint32_t n) { return op | n << 5 | d; }
uint32_t dnm(uint32_t op, uint32_t d, uint32_t n, uint32_t m) { return op | m << 16 | n << 5 | d; }

constexpr uint32_t kQ = 1u << 30;  // the 128-bit form; the "2" form of what widens or narrows
// Vectors: 4H <-> 4S, 2S <-> 2D.
constexpr uint32_t kFcvtl = 0x0e217800u, kFcvtn = 0x0e216800u, kFcvtlD = 0x0e617800u;
constexpr uint32_t kFcvtxn = 0x2e616800u;  // 2D to 2S, rounding to odd
constexpr uint32_t kXtn = 0x0e612800u, kSqxtn = 0x0e614800u, kUqxtn = 0x2e614800u;
constexpr uint32_t kSxtl = 0x0f10a400u, kUxtl = 0x2f10a400u;
constexpr uint32_t kFmul4s = 0x6e20dc00u, kFadd2d = 0x4e60d400u, kFsub2d = 0x4ee0d400u;
// Scalars.
constexpr uint32_t kHtoS = 0x1ee24000u, kHtoD = 0x1ee2c000u, kStoH = 0x1e23c000u, kDtoH = 0x1e63c000u;
constexpr uint32_t kDupH0 = 0x5e020400u, kDupS0 = 0x5e040400u;  // Hd (Sd) = Vn[0], the rest of Vd zero

// Registers for the stub's own use. The first may be the result's own, where that is no operand: it is
// then the first to be read for the result.
struct Stub {
  uint32_t* w;
  int n = 0;
  uint32_t taken;     // the instruction's registers
  uint32_t result;    // Vd where it may serve as a temporary, or 32
  uint32_t saved[8] = {};
  int nsaved = 0;
  uint32_t body[48];
  int nbody = 0;

  Stub(uint32_t* out, uint32_t operands, uint32_t d) : w(out), taken(operands | 1u << d),
                                                      result(operands >> d & 1 ? 32 : d) {}
  // For an instruction whose result is no vector register.
  Stub(uint32_t* out, uint32_t operands) : w(out), taken(operands), result(32) {}

  uint32_t get() {
    if (result < 32) {
      const uint32_t r = result;
      result = 32;
      return r;
    }
    return save();
  }
  uint32_t save() {
    result = 32;
    uint32_t r = 0;
    while (taken >> r & 1) ++r;
    taken |= 1u << r;
    return saved[nsaved++] = r;
  }
  void operator()(uint32_t insn) { body[nbody++] = insn; }

  size_t finish(uint64_t at, uint64_t site) {
    constexpr uint32_t kSp = 31, kRedZone = 128;
    if (nsaved > 1 && nsaved & 1) save();
    const uint32_t frame = kRedZone + static_cast<uint32_t>(nsaved) * 16;
    const auto pair = [&](uint32_t op, int i, uint32_t imm) {
      w[n++] = op | (imm / 16 & 0x7f) << 15 | saved[i + 1] << 10 | kSp << 5 | saved[i];
    };
    if (nsaved == 1) {
      w[n++] = 0x3c800c00u | ((0u - frame) & 0x1ff) << 12 | kSp << 5 | saved[0];  // str q, [sp, #-frame]!
    } else if (nsaved) {
      pair(0xad800000u, 0, 0u - frame);  // stp q, q, [sp, #-frame]!
      for (int i = 2; i < nsaved; i += 2) pair(0xad000000u, i, static_cast<uint32_t>(i) * 16);
    }
    for (int i = 0; i < nbody; ++i) w[n++] = body[i];
    if (nsaved == 1) {
      w[n++] = 0x3cc00400u | frame << 12 | kSp << 5 | saved[0];  // ldr q, [sp], #frame
    } else if (nsaved) {
      for (int i = 2; i < nsaved; i += 2) pair(0xad400000u, i, static_cast<uint32_t>(i) * 16);
      pair(0xacc00000u, 0, frame);  // ldp q, q, [sp], #frame
    }
    if (!pacga::encode_b(at + static_cast<uint64_t>(n) * 4, site + 4, &w[n])) return 0;
    return static_cast<size_t>(n + 1) * 4;
  }
};

uint32_t bits(uint32_t w, int hi, int lo) { return w >> lo & ((2u << (hi - lo)) - 1); }

// The second operand of a vector instruction: Vm, or one of its elements in every lane.
struct Second {
  uint32_t reg;
  bool every;  // reg holds the element in each of its four single-precision lanes already
};

// t = the lower or upper four lanes of v, in single precision.
void widen(Stub& c, uint32_t t, uint32_t v, bool upper) { c(dn(kFcvtl | (upper ? kQ : 0), t, v)); }

// ---- vectors: three operands ----

// What the three-operand instructions are, by U:a:opcode. The same bits name the single-precision
// instruction, except that it has them elsewhere (single()).
enum class Three { none, arithmetic, compare, pairwise, accumulate, fused };
Three three(uint32_t uao) {
  switch (uao) {
    case 0b00000: case 0b00010: case 0b00011: case 0b00110:  // FMAXNM FADD FMULX FMAX
    case 0b01000: case 0b01010: case 0b01110:                // FMINNM FSUB FMIN
    case 0b10011: case 0b10111: case 0b11010:                // FMUL FDIV FABD
      return Three::arithmetic;
    case 0b00100: case 0b10100: case 0b10101: case 0b11100: case 0b11101:  // FCMEQ FCMGE FACGE FCMGT FACGT
      return Three::compare;
    case 0b10000: case 0b10010: case 0b10110: case 0b11000: case 0b11110:  // F{MAXNM,ADD,MAX,MINNM,MIN}P
      return Three::pairwise;
    case 0b00001: case 0b01001:  // FMLA FMLS
      return Three::accumulate;
    case 0b00111: case 0b01111:  // FRECPS FRSQRTS
      return Three::fused;
    default: return Three::none;
  }
}
// The instruction on 4S (or, with sz, 2D).
uint32_t single(uint32_t uao, uint32_t sz = 0) {
  return 0x4e20c400u | (uao >> 4) << 29 | (uao >> 3 & 1) << 23 | sz << 22 | (uao & 7) << 11;
}

// An operation done in double precision on four lanes: x and y hold them in single precision. Into x, in
// single precision rounded to odd, so that rounding to half is the only one that counts.
template <class Op>
void in_double(Stub& c, uint32_t x, uint32_t y, uint32_t t, uint32_t u, uint32_t v, Op op) {
  c(dn(kFcvtlD, t, x)), c(dn(kFcvtlD, u, y)), c(op(t, t, u));
  c(dn(kFcvtlD | kQ, u, x)), c(dn(kFcvtlD | kQ, v, y)), c(op(u, u, v));
  c(dn(kFcvtxn, x, t)), c(dn(kFcvtxn | kQ, x, u));
}

// d.4H or d.8H = the operation uao on n and m.
void vector3(Stub& c, uint32_t uao, bool q, uint32_t d, uint32_t n, Second m) {
  const Three kind = three(uao);
  const uint32_t op = single(uao), narrow = kind == Three::compare ? kXtn : kFcvtn;
  if (kind == Three::arithmetic || kind == Three::compare) {
    const bool same = !m.every && m.reg == n;
    const uint32_t lo = c.get(), y = m.every ? m.reg : same ? lo : c.save();
    widen(c, lo, n, false);
    if (!m.every && !same) widen(c, y, m.reg, false);
    c(dnm(op, lo, lo, y));
    if (q) {
      const uint32_t hi = c.save();
      widen(c, hi, n, true);
      if (!m.every && !same) widen(c, y, m.reg, true);
      c(dnm(op, hi, hi, same ? hi : y));
      c(dn(narrow, d, lo)), c(dn(narrow | kQ, d, hi));
    } else {
      c(dn(narrow, d, lo));
    }
  } else if (kind == Three::pairwise) {
    const uint32_t lo = c.get(), y = c.save();
    widen(c, lo, n, false);
    if (!q) {
      widen(c, y, m.reg, false);
      c(dnm(op, lo, lo, y)), c(dn(narrow, d, lo));
      return;
    }
    const uint32_t hi = c.save();
    widen(c, y, n, true), c(dnm(op, lo, lo, y));
    widen(c, hi, m.reg, false), widen(c, y, m.reg, true), c(dnm(op, hi, hi, y));
    c(dn(narrow, d, lo)), c(dn(narrow | kQ, d, hi));
  } else {
    // FMLA, FMLS: the product of two half-precision numbers is exact in single precision, and its sum
    // with a third is, in double precision, exact or too far from a tie to matter. FRECPS and FRSQRTS
    // round once as well: whole in double precision.
    const uint32_t lo = c.get(), hi = q ? c.save() : 0, y = c.save(), t = c.save(), u = c.save(), v = c.save();
    for (const bool upper : {false, true}) {
      if (upper && !q) break;
      const uint32_t x = upper ? hi : lo;
      widen(c, x, n, upper);
      if (!m.every) widen(c, y, m.reg, upper);
      const uint32_t second = m.every ? m.reg : y;
      if (kind == Three::accumulate) {
        const uint32_t sum = uao >> 3 & 1 ? kFsub2d : kFadd2d;
        c(dnm(kFmul4s, t, x, second));
        widen(c, x, d, upper);
        // x = d's lanes, t = the products
        const uint32_t p = v;
        c(dn(0x4ea01c00u | t << 16, p, t));  // mov p, t
        in_double(c, x, p, t, u, y, [&](uint32_t r, uint32_t a, uint32_t b) { return dnm(sum, r, a, b); });
      } else {
        in_double(c, x, second, t, u, v, [&](uint32_t r, uint32_t a, uint32_t b) { return dnm(single(uao, 1), r, a, b); });
      }
    }
    c(dn(narrow, d, lo));
    if (q) c(dn(narrow | kQ, d, hi));
  }
}

// ---- vectors: one operand ----

enum class One { none, to_half, compare, to_signed, to_unsigned, from_signed, from_unsigned, negate, absolute };
One one(uint32_t ua, uint32_t opcode) {
  switch (ua << 5 | opcode) {
    case 0b00'11000: case 0b00'11001: case 0b01'11000: case 0b01'11001:  // FRINTN M P Z
    case 0b10'11000: case 0b10'11001: case 0b11'11001:                   // FRINTA X I
    case 0b01'11101: case 0b11'11101: case 0b11'11111:                   // FRECPE FRSQRTE FSQRT
      return One::to_half;
    case 0b01'01100: case 0b01'01101: case 0b01'01110: case 0b11'01100: case 0b11'01101:  // FCMGT EQ LT GE LE, zero
      return One::compare;
    case 0b00'11010: case 0b00'11011: case 0b00'11100: case 0b01'11010: case 0b01'11011:  // FCVT{N,M,A,P,Z}S
      return One::to_signed;
    case 0b10'11010: case 0b10'11011: case 0b10'11100: case 0b11'11010: case 0b11'11011:  // FCVT{N,M,A,P,Z}U
      return One::to_unsigned;
    case 0b00'11101: return One::from_signed;
    case 0b10'11101: return One::from_unsigned;
    case 0b11'01111: return One::negate;
    case 0b01'01111: return One::absolute;
    default: return One::none;
  }
}

// d = op, an instruction on 4S, of n: widened by `wide`, and narrowed by `narrow`.
void vector1(Stub& c, uint32_t op, uint32_t wide, uint32_t narrow, bool q, uint32_t d, uint32_t n) {
  const uint32_t lo = c.get();
  c(dn(wide, lo, n)), c(dn(op, lo, lo));
  if (q) {
    const uint32_t hi = c.save();
    c(dn(wide | kQ, hi, n)), c(dn(op, hi, hi));
    c(dn(narrow, d, lo)), c(dn(narrow | kQ, d, hi));
  } else {
    c(dn(narrow, d, lo));
  }
}

bool vector_misc(Stub& c, uint32_t ua, uint32_t opcode, bool q, uint32_t d, uint32_t n) {
  const uint32_t op = 0x4e200800u | (ua >> 1) << 29 | (ua & 1) << 23 | opcode << 12;
  switch (one(ua, opcode)) {
    case One::to_half: vector1(c, op, kFcvtl, kFcvtn, q, d, n); return true;
    case One::compare: vector1(c, op, kFcvtl, kXtn, q, d, n); return true;
    case One::to_signed: vector1(c, op, kFcvtl, kSqxtn, q, d, n); return true;
    case One::to_unsigned: vector1(c, op, kFcvtl, kUqxtn, q, d, n); return true;
    case One::from_signed: vector1(c, op, kSxtl, kFcvtn, q, d, n); return true;
    case One::from_unsigned: vector1(c, op, kUxtl, kFcvtn, q, d, n); return true;
    case One::negate:
    case One::absolute: {
      const uint32_t t = c.get(), form = q ? kQ : 0;
      c(0x0f04a400u | form | t);  // movi t, #0x80, lsl #8
      // eor d, n, t or bic d, n, t
      c(dnm((one(ua, opcode) == One::negate ? 0x2e201c00u : 0x0e601c00u) | form, d, n, t));
      return true;
    }
    default: return false;
  }
}

// ---- the instruction sets ----

bool vectors(Stub& c, uint32_t w) {
  const uint32_t d = w & 31, n = bits(w, 9, 5), m = bits(w, 20, 16);
  const bool scalar = bits(w, 28, 28), q = bits(w, 30, 30) && !scalar;
  const uint32_t u = bits(w, 29, 29), a = bits(w, 23, 23);
  // A scalar instruction is the vector's on four lanes, of which the first is kept.
  const auto done = [&] {
    if (scalar) c(dn(kDupH0, d, d));
    return true;
  };
  if ((w & 0x8f60c400u) == 0x0e400400u) {  // three of the same kind
    const uint32_t uao = u << 4 | a << 3 | bits(w, 13, 11);
    const Three kind = three(uao);
    if (kind == Three::none) return false;
    if (scalar && kind != Three::compare && kind != Three::fused && uao != 0b00011 && uao != 0b11010) return false;
    vector3(c, uao, q, d, n, {m, false});
    return done();
  }
  if ((w & 0x8f7e0c00u) == 0x0e780800u) {  // one operand
    const uint32_t opcode = bits(w, 16, 12);
    const One kind = one(u << 1 | a, opcode);
    if (scalar && (kind == One::negate || kind == One::absolute || (kind == One::to_half && opcode != 0b11101))) return false;
    return vector_misc(c, u << 1 | a, opcode, q, d, n) && done();
  }
  if ((w & 0x8fc00400u) == 0x0f000000u && bits(w, 13, 12) == 1 && (u == 0 || bits(w, 15, 12) == 9)) {  // by element
    const uint32_t opcode = bits(w, 15, 12);
    if (opcode == 13) return false;
    const uint32_t index = bits(w, 11, 11) << 2 | bits(w, 21, 20);
    const uint32_t uao = opcode == 1 ? 0b00001 : opcode == 5 ? 0b01001 : u ? 0b00011 : 0b10011;  // FMLA FMLS FMULX FMUL
    const uint32_t e = c.save();
    c(dn(0x0e000400u | (index << 2 | 2) << 16, e, bits(w, 19, 16)));  // dup e.4h, vm.h[index]
    widen(c, e, e, false);
    vector3(c, uao, q, d, n, {e, true});
    return done();
  }
  if ((w & 0xdf7f0c00u) == 0x5e300800u && !u) {  // scalar pairwise: F{MAXNM,ADD,MAX,MINNM,MIN}P Hd, Vn.2H
    const uint32_t opcode = bits(w, 16, 12) & 15;
    if (opcode != 12 && opcode != 15 && !(opcode == 13 && !a)) return false;
    const uint32_t t = c.get();
    widen(c, t, n, false);
    c(dn(0x7e300800u | a << 23 | opcode << 12, t, t)), c(dn(kStoH, d, t));
    return true;
  }
  if ((w & 0xbf7f0c00u) == 0x0e300800u) {  // across: F{MAX,MIN}{,NM}V Hd, Vn
    const uint32_t opcode = bits(w, 16, 12) & 15;
    if (opcode != 12 && opcode != 15) return false;
    const uint32_t t = c.get();
    widen(c, t, n, false);
    if (q) {
      const uint32_t y = c.save();
      widen(c, y, n, true), c(dnm(single(a << 3 | (opcode == 15 ? 6 : 0)), t, t, y));
    }
    c(dn(0x6e300800u | a << 23 | opcode << 12, t, t)), c(dn(kStoH, d, t));
    return true;
  }
  if ((w & 0x8ff0fc00u) == 0x0f10e400u || (w & 0x8ff0fc00u) == 0x0f10fc00u) {  // fixed point
    const bool from = bits(w, 15, 11) == 0b11100;
    // The immediate is 32 less the fraction's bits; for 4S it is 64 less them.
    const uint32_t op = (w & 0x2000fc00u) | 0x4f000000u | (bits(w, 22, 16) + 32) << 16;
    if (from) vector1(c, op, u ? kUxtl : kSxtl, kFcvtn, q, d, n);
    else vector1(c, op, kFcvtl, u ? kUqxtn : kSqxtn, q, d, n);
    return done();
  }
  if ((w & 0xbff8fc00u) == 0x0f00fc00u) {  // FMOV Vd, #imm
    const uint32_t imm8 = bits(w, 18, 16) << 5 | n, form = w & kQ;
    const uint32_t half = (imm8 & 0x80) << 8 | (imm8 & 0x40 ? 0x3000u : 0x4000u) | (imm8 & 0x3f) << 6;
    const auto byte = [&](uint32_t op, uint32_t v) { c(op | form | (v >> 5) << 16 | (v & 31) << 5 | d); };
    byte(0x0f00a400u, half >> 8);                        // movi d, #hi, lsl #8
    if (half & 0xff) byte(0x0f009400u, half & 0xff);  // orr d, #lo
    return true;
  }
  return false;
}

bool scalars(Stub& c, uint32_t w) {
  const uint32_t d = w & 31, n = bits(w, 9, 5), m = bits(w, 20, 16);
  const uint32_t s = w & ~0x00c00000u;  // the same instruction in single precision
  const auto with = [&](uint32_t rd, uint32_t rn, uint32_t rm) { return (s & ~0x001f03ffu) | rm << 16 | rn << 5 | rd; };
  const auto to_s = [&](uint32_t t, uint32_t v) { c(dn(kHtoS, t, v)); };
  if ((w & 0xffe00c00u) == 0x1ee00800u && bits(w, 15, 12) <= 8) {  // two operands
    const uint32_t x = c.get(), y = m == n ? x : c.save();
    to_s(x, n);
    if (y != x) to_s(y, m);
    c(with(x, x, y)), c(dn(kStoH, d, x));
    return true;
  }
  if ((w & 0xfffc7c00u) == 0x1ee04000u || (w & 0xfffc7c00u) == 0x1ee44000u) {  // one operand
    const uint32_t opcode = bits(w, 20, 15);
    if (opcode == 0 || opcode == 13 || opcode > 15 || (opcode > 3 && opcode < 8)) return false;
    to_s(d, n), c((s & ~0x3ffu) | d << 5 | d), c(dn(kStoH, d, d));
    return true;
  }
  if ((w & 0xffe0fc07u) == 0x1ee02000u) {  // FCMP, FCMPE
    const bool zero = w & 8;
    const uint32_t x = c.save(), y = zero || m == n ? x : c.save();
    to_s(x, n);
    if (y != x) to_s(y, m);
    c((s & ~0x001f03e0u) | (zero ? 0 : y) << 16 | x << 5);
    return true;
  }
  if ((w & 0xffe00c00u) == 0x1ee00400u) {  // FCCMP, FCCMPE
    const uint32_t x = c.save(), y = m == n ? x : c.save();
    to_s(x, n);
    if (y != x) to_s(y, m);
    c((s & ~0x001f03e0u) | y << 16 | x << 5);
    return true;
  }
  if ((w & 0xffe00c00u) == 0x1ee00c00u) {  // FCSEL
    c(s), c(dn(kDupH0, d, d));
    return true;
  }
  if ((w & 0xffe01fe0u) == 0x1ee01000u) {  // FMOV Hd, #imm
    c(s), c(dn(kStoH, d, d));
    return true;
  }
  if ((w & 0xffc00000u) == 0x1fc00000u) {  // F{N}MADD, F{N}MSUB: exact in double precision, as above
    const uint32_t a = bits(w, 14, 10), x = c.get();
    const uint32_t y = m == n ? x : c.save(), z = a == n ? x : a == m ? y : c.save();
    c(dn(kHtoD, x, n));
    if (y != x) c(dn(kHtoD, y, m));
    if (z != x && z != y) c(dn(kHtoD, z, a));
    c((w & 0xff208000u) | 1u << 22 | y << 16 | z << 10 | x << 5 | x), c(dn(kDtoH, d, x));
    return true;
  }
  if ((w & 0x7fe00000u) == 0x1ec00000u && (w >> 31 || w & 0x8000)) {  // to and from fixed point
    const uint32_t mode = bits(w, 20, 16);
    if (mode == 2 || mode == 3) {  // SCVTF, UCVTF
      c((w & ~0x00c00000u) | 1u << 22), c(dn(kDtoH, d, d));
      return true;
    }
    if (mode != 24 && mode != 25) return false;
    const uint32_t t = c.save();  // FCVTZS, FCVTZU
    to_s(t, n), c((s & ~0x3e0u) | t << 5);
    return true;
  }
  if ((w & 0x7fe0fc00u) == 0x1ee00000u) {  // to and from integers
    const uint32_t mode = bits(w, 20, 16);  // rmode:opcode
    if (mode == 2 || mode == 3) {         // SCVTF, UCVTF: what double precision rounds is infinite in half
      c((w & ~0x00c00000u) | 1u << 22), c(dn(kDtoH, d, d));
      return true;
    }
    if (mode == 7) {  // FMOV Hd, Wn
      c(dn(0x1e270000u, d, n)), c(dn(kDupH0, d, d));
      return true;
    }
    if ((mode & 6) == 0 || mode == 4 || mode == 5) {  // FCVT{N,P,M,Z,A}{S,U}
      const uint32_t t = c.save();
      to_s(t, n), c((s & ~0x3e0u) | t << 5);
      return true;
    }
  }
  return false;
}

// SQRDMLAH, SQRDMLSH: d is widened to stand as far up as the doubled product, and all is rounded once.
bool rounding_doubling(Stub& c, uint32_t w) {
  const uint32_t d = w & 31, n = bits(w, 9, 5), size = bits(w, 23, 22);
  const bool element = (w & 0xaf00d400u) == 0x2f00d000u, scalar = bits(w, 28, 28) && bits(w, 30, 30);
  if (size != 1 && size != 2) return false;
  // Scalar by element has bits 30 and 28 set as well as vectors' by element have 28.
  const bool single_lane = element ? bits(w, 31, 28) == 7 : scalar;
  const bool q = bits(w, 30, 30) && !single_lane, subtract = bits(w, element ? 13 : 11, element ? 13 : 11);
  const uint32_t shift = size == 1 ? 15 : 31;
  uint32_t product = (element ? 0x0f002000u | (w & 0x003f0800u) | (subtract ? 0x4000u : 0)
                              : 0x0e208000u | (w & 0x001f0000u) | (subtract ? 0x2000u : 0)) | size << 22 | n << 5;
  const uint32_t lo = c.save(), hi = q ? c.save() : 0;
  for (const bool upper : {false, true}) {
    if (upper && !q) break;
    const uint32_t t = upper ? hi : lo, two = upper ? kQ : 0;
    c(dn(0x0f00a400u | two | (shift * 2 + 1) << 16, t, d));  // sshll t, d, #shift
    c(product | two | t);                                    // smlal or smlsl
  }
  const uint32_t narrow = 0x0f009c00u | (shift + 2) << 16;  // sqrshrn, #shift
  c(dn(narrow, d, lo));
  if (q) c(dn(narrow | kQ, d, hi));
  if (single_lane) c(dn(size == 1 ? kDupH0 : kDupS0, d, d));
  return true;
}

// SDOT, UDOT: the products of bytes, added by twos and again by twos.
bool dot(Stub& c, uint32_t w) {
  const uint32_t d = w & 31, n = bits(w, 9, 5), u = w & 0x20000000u;
  const bool q = w & kQ, element = bits(w, 28, 24) == 0b01111;
  uint32_t m = bits(w, 20, 16);
  const uint32_t lo = c.save();
  if (element) {
    const uint32_t index = bits(w, 11, 11) << 1 | bits(w, 21, 21), e = c.save();
    c(dn(0x4e000400u | (index << 3 | 4) << 16, e, m));  // dup e.4s, vm.s[index]
    m = e;
  }
  const uint32_t mull = 0x0e20c000u | u, addlp = 0x4e602800u | u;
  c(dnm(mull, lo, n, m)), c(dn(addlp, lo, lo));
  uint32_t hi = lo;
  if (q) {
    hi = c.save();
    c(dnm(mull | kQ, hi, n, m)), c(dn(addlp, hi, hi));
  }
  c(dnm(0x4ea0bc00u, lo, lo, hi));                     // addp lo.4s, lo.4s, hi.4s
  c(dnm(0x0ea08400u | (q ? kQ : 0), d, d, lo));  // add
  return true;
}

// Which vector registers w reads, d among them where it adds to it.
struct Uses {
  uint32_t read;
  bool vector_result;
};
Uses uses(uint32_t w) {
  const uint32_t d = 1u << (w & 31), n = 1u << bits(w, 9, 5), m = 1u << bits(w, 20, 16);
  if (bits(w, 28, 25) == 0b1111 && bits(w, 31, 29) == 0) {  // scalar arithmetic
    if ((w & 0xffc00000u) == 0x1fc00000u) return {n | m | 1u << bits(w, 14, 10), true};
    if ((w & 0xfffc7c00u) == 0x1ee04000u || (w & 0xfffc7c00u) == 0x1ee44000u) return {n, true};
    if ((w & 0xffe0fc07u) == 0x1ee02000u || (w & 0xffe00c00u) == 0x1ee00400u) return {n | m, false};
    if ((w & 0xffe00c00u) == 0x1ee00800u || (w & 0xffe00c00u) == 0x1ee00c00u) return {n | m, true};
  }
  if ((w & 0x7f20fc00u) == 0x1e200000u || (w & 0x7f200000u) == 0x1e000000u) return {n, false};  // integers: one of n and d is none of these
  // Vectors. An element's register is Vm or its lower half; both count as read.
  return {n | m | 1u << bits(w, 19, 16) | d * (bits(w, 27, 24) == 0b1111 || (w & 0x9f60fc00u) == 0x0e400c00u ||
                                                (w & 0xbf00f400u) == 0x2e008400u || (w & 0xff00f400u) == 0x7e008400u ||
                                                (w & 0xbfe0fc00u) == 0x0e809400u || (w & 0xbfe0fc00u) == 0x2e809400u), true};
}

}  // namespace

uint32_t plain_form(uint32_t w) {
  if ((w & 0xfffffc00u) == 0x1ee04000u) return kDupH0 | (w & 0x3ffu);      // FMOV Hd, Hn
  if ((w & 0x7ffffc00u) == 0x1ee60000u) return 0x0e023c00u | (w & 0x3ffu);  // FMOV Wd|Xd, Hn: UMOV Wd, Vn.H[0]
  // FABS Vd, Vd: BIC Vd, #0x80, LSL #8
  if ((w & 0xbffffc00u) == 0x0ef8f800u && (w & 31) == bits(w, 9, 5)) return 0x2f04b400u | (w & kQ) | (w & 31);
  return 0;
}

bool is_plain(uint32_t w) {
  return (w & 0xfffffc00u) == kDupH0 || (w & 0xfffffc00u) == 0x0e023c00u || (w & 0xbfffffe0u) == 0x2f04b400u;
}

size_t emit_stub(uint32_t* out, uint64_t at, uint64_t site, uint32_t w) {
  const Uses use = uses(w);
  Stub c = use.vector_result ? Stub(out, use.read, w & 31) : Stub(out, use.read);
  bool ok;
  if (const uint32_t p = plain_form(w)) c(p), ok = true;
  else if ((w & 0x7e000000u) == 0x1e000000u) ok = scalars(c, w);
  else if ((w & 0xbf20f400u) == 0x2e008400u || (w & 0xff20f400u) == 0x7e008400u || (w & 0xbf00d400u) == 0x2f00d000u ||
           (w & 0xff00d400u) == 0x7f00d000u) ok = rounding_doubling(c, w);
  else if ((w & 0x9fe0fc00u) == 0x0e809400u || (w & 0x9fc0f400u) == 0x0f80e000u) ok = dot(c, w);
  else ok = vectors(c, w);
  return ok ? c.finish(at, site) : 0;
}

}  // namespace idroid::fp16
