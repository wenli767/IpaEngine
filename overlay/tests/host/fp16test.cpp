// SPDX-License-Identifier: GPL-3.0-or-later

// Host test of the stubs for half-precision arithmetic, SQRDMLAH and SDOT (kernel/fp16.h, docs/lse.md),
// run on an arm64 device:
//   fp16test [forms|traps|speed]    all of them without an argument
// forms  every instruction, with registers that coincide: its stub against a model in exact arithmetic.
//        Where the processor has FEAT_FP16, FEAT_RDM and FEAT_DotProd, the instruction itself is held
//        against the same model, so that the model is checked too.
// traps  code as a compiler makes it, on a processor without them: SIGILL, the stub, the rewritten site.
// speed  what some of them cost.
#include <arm_neon.h>
#include <asm/hwcap.h>
#include <sys/auxv.h>
#include <time.h>

#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

#include "stubtraps.h"
#include "../../kernel/pacga.h"

static int failures = 0;
static void expect(bool ok, const char* what) {
  if (!ok) fprintf(stderr, "FAIL %s\n", what), ++failures;
}
static bool has_all() {
  constexpr unsigned long kAll = HWCAP_FPHP | HWCAP_ASIMDHP | HWCAP_ASIMDRDM | HWCAP_ASIMDDP;
  return (getauxval(AT_HWCAP) & kAll) == kAll;
}

// ---- half precision in exact arithmetic (long double has 113 bits) ----
using real = long double;
using u16 = uint16_t;
constexpr u16 kNan = 0x7e00, kInf = 0x7c00;
static bool is_nan(u16 h) { return (h & 0x7fff) > kInf; }
static real value(u16 h) {
  const int e = h >> 10 & 31, f = h & 1023;
  const real v = e == 31 ? (f ? NAN : INFINITY) : e ? ldexpl(1024 + f, e - 25) : ldexpl(f, -24);
  return h & 0x8000 ? -v : v;
}
static u16 half(real v) {  // to the nearest, ties to even
  if (std::isnan(v)) return kNan;
  const u16 sign = std::signbit(v) ? 0x8000 : 0;
  v = fabsl(v);
  if (std::isinf(v)) return sign | kInf;
  if (v == 0) return sign;
  int e = ilogbl(v);
  if (e < -14) e = -14;
  const real q = rintl(ldexpl(v, 10 - e));  // in units of the last place
  if (q >= 2048 && e == 15) return sign | kInf;
  if (e > 15) return sign | kInf;
  const int k = static_cast<int>(q);
  return sign | static_cast<u16>(e == -14 ? k : (e + 14) * 1024 + k);
}
static bool zero(u16 a) { return !(a & 0x7fff); }
static bool inf(u16 a) { return (a & 0x7fff) == kInf; }
static u16 sign_of(u16 a, u16 b) { return (a ^ b) & 0x8000; }

static u16 h_mul(u16 a, u16 b) { return half(value(a) * value(b)); }
static u16 h_mulx(u16 a, u16 b) { return (inf(a) && zero(b)) || (zero(a) && inf(b)) ? sign_of(a, b) | 0x4000 : h_mul(a, b); }
static u16 h_add(u16 a, u16 b) { return half(value(a) + value(b)); }
static u16 h_sub(u16 a, u16 b) { return half(value(a) - value(b)); }
static u16 h_div(u16 a, u16 b) { return half(value(a) / value(b)); }
static u16 h_abd(u16 a, u16 b) { return half(fabsl(value(a) - value(b))); }
static u16 h_max(u16 a, u16 b) {
  if (is_nan(a) || is_nan(b)) return kNan;
  if (zero(a) && zero(b)) return a & b;
  return value(a) > value(b) ? a : b;
}
static u16 h_min(u16 a, u16 b) {
  if (is_nan(a) || is_nan(b)) return kNan;
  if (zero(a) && zero(b)) return a | b;
  return value(a) < value(b) ? a : b;
}
static u16 h_maxnm(u16 a, u16 b) { return is_nan(a) ? b : is_nan(b) ? a : h_max(a, b); }
static u16 h_minnm(u16 a, u16 b) { return is_nan(a) ? b : is_nan(b) ? a : h_min(a, b); }
// a + b * c, rounded once. The sum of a half and a product of two needs at most 81 bits.
static u16 h_fma(u16 a, u16 b, u16 c) { return half(value(b) * value(c) + value(a)); }
static u16 h_neg(u16 a) { return a ^ 0x8000; }
static u16 h_recps(u16 a, u16 b) { return (inf(a) && zero(b)) || (zero(a) && inf(b)) ? 0x4000 : half(2 - value(a) * value(b)); }
static u16 h_rsqrts(u16 a, u16 b) { return (inf(a) && zero(b)) || (zero(a) && inf(b)) ? 0x3e00 : half((3 - value(a) * value(b)) / 2); }
static u16 mask(bool b) { return b ? 0xffff : 0; }
static u16 c_eq(u16 a, u16 b) { return mask(value(a) == value(b)); }
static u16 c_ge(u16 a, u16 b) { return mask(value(a) >= value(b)); }
static u16 c_gt(u16 a, u16 b) { return mask(value(a) > value(b)); }
static u16 ac_ge(u16 a, u16 b) { return mask(fabsl(value(a)) >= fabsl(value(b))); }
static u16 ac_gt(u16 a, u16 b) { return mask(fabsl(value(a)) > fabsl(value(b))); }

static real r_even(real v) { return rintl(v); }
static real r_up(real v) { return ceill(v); }
static real r_down(real v) { return floorl(v); }
static real r_zero(real v) { return truncl(v); }
static real r_away(real v) { return roundl(v); }
static uint64_t to_int(real v, int bits, bool is_signed) {
  if (std::isnan(v)) return 0;
  const real top = is_signed ? ldexpl(1, bits - 1) - 1 : ldexpl(1, bits) - 1, low = is_signed ? -ldexpl(1, bits - 1) : 0;
  if (v > top) v = top;
  if (v < low) v = low;
  const uint64_t r = v < 0 ? 0 - static_cast<uint64_t>(-v) : static_cast<uint64_t>(v);
  return bits == 64 ? r : r & ((1ull << bits) - 1);
}
// The estimates: RecipEstimate and RecipSqrtEstimate of the Arm ARM.
static u16 h_recpe(u16 a) {
  if (is_nan(a)) return kNan;
  const u16 s = a & 0x8000;
  if (inf(a)) return s;
  if (zero(a)) return s | kInf;
  const real v = fabsl(value(a));
  if (v < ldexpl(1, -16)) return s | kInf;
  const int e = ilogbl(v);
  const int scaled = static_cast<int>(ldexpl(v, 8 - e));  // 256..511
  const int x = scaled * 2 + 1, r = ((1 << 19) / x + 1) / 2;
  return s | half(ldexpl(r, -9 - e + 0) * 1);
}
static u16 h_rsqrte(u16 a) {
  if (is_nan(a)) return kNan;
  if (zero(a)) return (a & 0x8000) | kInf;
  if (a & 0x8000) return kNan;
  if (inf(a)) return 0;
  const real v = value(a);
  const int e = ilogbl(v);
  // An even exponent e means a mantissa in [1,2), an odd one in [2,4) for 2^(e-1).
  int x = static_cast<int>(ldexpl(v, 8 - e));  // 256..511
  const bool odd = e & 1;
  int in = odd ? x : x / 2;  // of 9 bits: 128..255 for [0.25,0.5), 256..511 for [0.5,1)
  if (in < 256) in = in * 2 + 1;
  else in = (in >> 1) << 1, in = (in + 1) * 2;
  int b = 512;
  while (static_cast<int64_t>(in) * (b + 1) * (b + 1) < (1 << 28)) ++b;
  const int r = (b + 1) / 2;  // 256..511, of 256
  const int half_e = odd ? (e + 1) / 2 : (e + 2) / 2;
  return half(ldexpl(r, -8 - half_e));
}

// ---- a machine, before and after ----
union Vec {
  uint8_t b[16];
  int8_t sb[16];
  u16 h[8];
  int16_t sh[8];
  uint32_t s[4];
  int32_t ss[4];
  uint64_t d[2];
};
struct Machine {
  Vec v[32];
  uint64_t x[32];
  uint32_t nzcv;
  uint32_t written;  // the vector registers the model gave a result
};
using Model = std::function<void(Machine&)>;

struct alignas(16) Table {
  Vec v[32];
  uint64_t x[31], sp_after, nzcv, sp_before, canary, red[16];
};
constexpr int kX = 512, kSpAfter = kX + 31 * 8, kNzcv = kSpAfter + 8, kSpBefore = kNzcv + 8, kCanary = kSpBefore + 8, kRed = kCanary + 8;

static uint32_t pair(bool load, uint32_t t, uint32_t t2, uint32_t n, int off) {
  return (load ? 0xa9400000u : 0xa9000000u) | (static_cast<uint32_t>(off / 8) & 0x7f) << 15 | t2 << 10 | n << 5 | t;
}
static uint32_t single(bool load, uint32_t t, uint32_t n, int off) {
  return (load ? 0xf9400000u : 0xf9000000u) | static_cast<uint32_t>(off / 8) << 10 | n << 5 | t;
}
static uint32_t vpair(bool load, uint32_t t, uint32_t n, int off) {
  return (load ? 0xad400000u : 0xad000000u) | (static_cast<uint32_t>(off / 16) & 0x7f) << 15 | (t + 1) << 10 | n << 5 | t;
}
constexpr uint32_t kFrame = 192;

static uint8_t* g_code;
constexpr size_t kCode = 0x4000, kStubAt = 0x1000, kRunAt = 0x2000;
static bool writable(bool on) {
  if (mprotect(g_code, kCode, on ? PROT_READ | PROT_WRITE : PROT_READ | PROT_EXEC) != 0) return perror("mprotect"), false;
  if (!on) __builtin___clear_cache(reinterpret_cast<char*>(g_code), reinterpret_cast<char*>(g_code + kCode));
  return true;
}
static size_t emit_run(uint32_t* w, uint32_t insn) {
  size_t n = 0;
  w[n++] = 0xd10003ffu | kFrame << 10;
  for (uint32_t r = 19; r <= 29; r += 2) w[n++] = pair(false, r, r + 1, 31, 8 * (r - 19));
  for (uint32_t r = 8; r < 16; r += 2) w[n++] = 0x6d000000u | (96 + (r - 8) * 8) / 8 << 15 | (r + 1) << 10 | 31 << 5 | r;
  w[n++] = single(false, 0, 31, 160);
  w[n++] = 0x910003e1u, w[n++] = single(false, 1, 0, kSpBefore);
  w[n++] = single(true, 1, 0, kCanary);
  for (int off = -16; off >= -128; off -= 16) w[n++] = pair(false, 1, 1, 31, off);
  w[n++] = single(true, 1, 0, kNzcv), w[n++] = 0xd51b4201u;
  for (uint32_t r = 0; r < 32; r += 2) w[n++] = vpair(true, r, 0, 16 * r);
  for (uint32_t r = 1; r <= 30; ++r) if (r != 18) w[n++] = single(true, r, 0, kX + 8 * r);
  w[n++] = single(true, 0, 0, kX);
  const size_t site = n;
  w[n++] = insn;
  w[n++] = pair(false, 0, 1, 31, 168), w[n++] = single(true, 0, 31, 160);
  for (uint32_t r = 2; r <= 30; ++r) if (r != 18) w[n++] = single(false, r, 0, kX + 8 * r);
  w[n++] = pair(true, 2, 3, 31, 168), w[n++] = single(false, 2, 0, kX), w[n++] = single(false, 3, 0, kX + 8);
  w[n++] = 0x910003e2u, w[n++] = single(false, 2, 0, kSpAfter);
  w[n++] = 0xd53b4202u, w[n++] = single(false, 2, 0, kNzcv);
  for (uint32_t r = 0; r < 32; r += 2) w[n++] = vpair(false, r, 0, 16 * r);
  for (int i = 0; i < 8; ++i) {
    w[n++] = pair(true, 2, 3, 31, -128 + 16 * i);
    w[n++] = single(false, 2, 0, kRed + 16 * i), w[n++] = single(false, 3, 0, kRed + 16 * i + 8);
  }
  for (uint32_t r = 8; r < 16; r += 2) w[n++] = 0x6d400000u | (96 + (r - 8) * 8) / 8 << 15 | (r + 1) << 10 | 31 << 5 | r;
  for (uint32_t r = 19; r <= 29; r += 2) w[n++] = pair(true, r, r + 1, 31, 8 * (r - 19));
  w[n++] = 0x910003ffu | kFrame << 10, w[n++] = 0xd65f03c0u;
  return site;
}

static std::mt19937_64 g_rng(11);
static bool g_hardware;
static size_t g_largest;
static int g_cases;

static u16 random_half() {
  static const u16 special[] = {0, 0x8000, 1, 0x8001, 0x3ff, 0x400, 0x8400, 0x3bff, 0x3c00, 0xbc00, 0x3c01, 0x3800, 0x3801, 0x3e00, 0x4100,
                                0xc100, 0x4000, 0x7bff, 0xfbff, 0x7800, 0x7c00, 0xfc00, 0x7e00, 0xfe00, 0x77ff, 0x7bfe, 0x100, 0x200, 0x201};
  const uint64_t r = g_rng();
  u16 h = r & 7 ? static_cast<u16>(r >> 8) : special[(r >> 8) % (sizeof special / 2)];
  if ((r & 0x70) == 0) h = (h & 0x83ff) | static_cast<u16>((13 + (r >> 32) % 5) << 10);  // near one
  return is_nan(h) ? h | 0x200 : h;  // no signalling NaN: a stub takes it for a quiet one
}

// halves: the lanes of the result are half-precision numbers, of which any NaN is as good as another.
static void run(const std::string& name, uint32_t insn, const Model& model, bool halves = true, int rounds = 6) {
  if (failures >= 20) return;
  ++g_cases;
  if (!writable(true)) return;
  auto* code = reinterpret_cast<uint32_t*>(g_code + kRunAt);
  const size_t at = emit_run(code, insn);
  if (!g_hardware) {
    const uint64_t site = reinterpret_cast<uint64_t>(code + at), stub_at = reinterpret_cast<uint64_t>(g_code + kStubAt);
    uint32_t stub[fp16::kStubBytes / 4 + 32];
    const size_t size = fp16::emit_stub(stub, stub_at, site, insn);
    if (size > g_largest) g_largest = size;
    if (!size || size > fp16::kStubBytes || !pacga::encode_b(site, stub_at, &code[at])) {
      fprintf(stderr, "FAIL %s %08x: stub of %zu bytes\n", name.c_str(), insn, size);
      return void(++failures);
    }
    memcpy(g_code + kStubAt, stub, size);
  }
  if (!writable(false)) return;
  for (int round = 0; round < rounds; ++round) {
    Machine m;
    for (auto& v : m.v) for (auto& h : v.h) h = random_half();
    for (auto& x : m.x) x = round & 1 ? g_rng() : (g_rng() & 0x1ffff) - (g_rng() & 0xffff);
    m.nzcv = static_cast<uint32_t>(g_rng() & 15) << 28;
    m.written = 0;
    Table t;
    memcpy(t.v, m.v, sizeof t.v), memcpy(t.x, m.x, sizeof t.x);
    t.nzcv = m.nzcv, t.canary = g_rng();
    const uint64_t canary = t.canary;
    reinterpret_cast<void (*)(Table*)>(code)(&t);
    const Machine before = m;
    m.x[31] = 0;
    model(m);
    bool ok = t.nzcv == m.nzcv && t.sp_before == t.sp_after;
    int where = -1;
    for (int r = 0; r <= 30; ++r) if (r != 18 && t.x[r] != m.x[r]) ok = false, where = 100 + r;
    for (int r = 0; r < 32; ++r) for (int i = 0; i < 8; ++i)
      if (t.v[r].h[i] != m.v[r].h[i] && !(halves && is_nan(t.v[r].h[i]) && is_nan(m.v[r].h[i]) && (m.written >> r & 1)))
        ok = false, where = r * 8 + i + 1000;
    for (uint64_t c : t.red) ok &= c == canary;
    if (!ok) {
      const uint32_t d = insn & 31, n = insn >> 5 & 31, mm = insn >> 16 & 31;
      fprintf(stderr, "FAIL %s %08x %s round %d at %d nzcv %08x for %08x\n  got  %016" PRIx64 "%016" PRIx64 " x %" PRIx64 "\n  want %016" PRIx64 "%016" PRIx64 " x %" PRIx64
              "\n  n %016" PRIx64 "%016" PRIx64 " m %016" PRIx64 "%016" PRIx64 " d %016" PRIx64 "%016" PRIx64 "\n",
              name.c_str(), insn, g_hardware ? "hardware" : "stub", round, where, static_cast<uint32_t>(t.nzcv), m.nzcv, t.v[d].d[1], t.v[d].d[0], d < 31 ? t.x[d] : 0,
              m.v[d].d[1], m.v[d].d[0], m.x[d], before.v[n].d[1], before.v[n].d[0], before.v[mm].d[1], before.v[mm].d[0], before.v[d].d[1], before.v[d].d[0]);
      return void(++failures);
    }
  }
}

// ---- all forms ----
struct Regs { uint32_t d, n, m; };
constexpr Regs kRegs[] = {{0, 1, 2}, {1, 1, 2}, {2, 1, 2}, {3, 4, 4}, {5, 5, 5}, {31, 30, 29}, {0, 31, 0}, {9, 8, 15}, {6, 0, 1}};

// Gives Vd its lanes; what lies above them is zero.
template <class F>
static void lanes(Machine& m, uint32_t d, int count, F f) {
  Vec r{};
  for (int i = 0; i < count; ++i) r.h[i] = f(i);
  m.v[d] = r;
  m.written |= 1u << d;
}

static void three_operands() {
  struct Op { const char* name; uint32_t u, a, opc; u16 (*f)(u16, u16); bool scalar, halves; };
  const Op ops[] = {{"fmaxnm", 0, 0, 0, h_maxnm, false, true}, {"fadd", 0, 0, 2, h_add, false, true}, {"fmulx", 0, 0, 3, h_mulx, true, true},
    {"fcmeq", 0, 0, 4, c_eq, true, false}, {"fmax", 0, 0, 6, h_max, false, true}, {"frecps", 0, 0, 7, h_recps, true, true},
    {"fminnm", 0, 1, 0, h_minnm, false, true}, {"fsub", 0, 1, 2, h_sub, false, true}, {"fmin", 0, 1, 6, h_min, false, true},
    {"frsqrts", 0, 1, 7, h_rsqrts, true, true}, {"fmul", 1, 0, 3, h_mul, false, true}, {"fcmge", 1, 0, 4, c_ge, true, false},
    {"facge", 1, 0, 5, ac_ge, true, false}, {"fdiv", 1, 0, 7, h_div, false, true}, {"fabd", 1, 1, 2, h_abd, true, true},
    {"fcmgt", 1, 1, 4, c_gt, true, false}, {"facgt", 1, 1, 5, ac_gt, true, false}};
  for (const Regs& r : kRegs) {
    const uint32_t regs = r.m << 16 | r.n << 5 | r.d;
    for (const Op& o : ops) for (int form = 0; form < (o.scalar ? 3 : 2); ++form) {  // 4H, 8H, H
      const uint32_t w = (form == 2 ? 0x5e400400u : 0x0e400400u | static_cast<uint32_t>(form) << 30) | o.u << 29 | o.a << 23 | o.opc << 11 | regs;
      run(o.name, w, [=](Machine& m) { lanes(m, r.d, form == 2 ? 1 : form ? 8 : 4, [&](int i) { return o.f(m.v[r.n].h[i], m.v[r.m].h[i]); }); }, o.halves, 40);
    }
    for (int q = 0; q < 2; ++q) for (int minus = 0; minus < 2; ++minus)
      run(minus ? "fmls" : "fmla", 0x0e400c00u | static_cast<uint32_t>(q << 30 | minus << 23) | regs, [=](Machine& m) {
        lanes(m, r.d, q ? 8 : 4, [&](int i) { return h_fma(m.v[r.d].h[i], minus ? h_neg(m.v[r.n].h[i]) : m.v[r.n].h[i], m.v[r.m].h[i]); });
      }, true, 200);
    const Op pairs[] = {{"fmaxnmp", 1, 0, 0, h_maxnm, true, true}, {"faddp", 1, 0, 2, h_add, true, true}, {"fmaxp", 1, 0, 6, h_max, true, true},
                        {"fminnmp", 1, 1, 0, h_minnm, true, true}, {"fminp", 1, 1, 6, h_min, true, true}};
    for (const Op& o : pairs) {
      for (int q = 0; q < 2; ++q)
        run(o.name, 0x2e400400u | static_cast<uint32_t>(q) << 30 | o.a << 23 | o.opc << 11 | regs, [=](Machine& m) {
          const int c = q ? 8 : 4;
          lanes(m, r.d, c, [&](int i) { const Vec& s = m.v[i < c / 2 ? r.n : r.m]; const int k = i * 2 % c; return o.f(s.h[k], s.h[k + 1]); });
        });
      const uint32_t code = o.opc == 0 ? 12 : o.opc == 2 ? 13 : 15;
      run(std::string(o.name) + " h", 0x5e300800u | o.a << 23 | code << 12 | r.n << 5 | r.d,
          [=](Machine& m) { lanes(m, r.d, 1, [&](int) { return o.f(m.v[r.n].h[0], m.v[r.n].h[1]); }); });
      if (o.opc != 2) for (int q = 0; q < 2; ++q)
        run(std::string(o.name) + " across", 0x0e300800u | static_cast<uint32_t>(q) << 30 | o.a << 23 | code << 12 | r.n << 5 | r.d, [=](Machine& m) {
          u16 v = m.v[r.n].h[0];
          for (int i = 1; i < (q ? 8 : 4); ++i) v = o.f(v, m.v[r.n].h[i]);
          lanes(m, r.d, 1, [&](int) { return v; });
        });
    }
    // By element, whose register is one of the lower sixteen.
    const uint32_t vm = r.m & 15;
    for (uint32_t index = 0; index < 8; ++index) for (int form = 0; form < 3; ++form) for (int kind = 0; kind < 4; ++kind) {
      static const char* const names[] = {"fmla elem", "fmls elem", "fmul elem", "fmulx elem"};
      const uint32_t code = kind == 0 ? 1 : kind == 1 ? 5 : 9;
      const uint32_t w = (form == 2 ? 0x5f000000u : 0x0f000000u | static_cast<uint32_t>(form) << 30) | static_cast<uint32_t>(kind == 3) << 29 |
                         (index & 3) << 20 | (index >> 2) << 11 | vm << 16 | code << 12 | r.n << 5 | r.d;
      run(names[kind], w, [=](Machine& m) {
        const u16 e = m.v[vm].h[index];
        lanes(m, r.d, form == 2 ? 1 : form ? 8 : 4, [&](int i) {
          const u16 a = m.v[r.n].h[i];
          return kind == 0 ? h_fma(m.v[r.d].h[i], a, e) : kind == 1 ? h_fma(m.v[r.d].h[i], h_neg(a), e) : kind == 2 ? h_mul(a, e) : h_mulx(a, e);
        });
      });
    }
  }
}

static void one_operand() {
  using F = std::function<u16(u16)>;
  struct Op { const char* name; uint32_t u, a, opc; F f; bool scalar, halves; };
  const auto round_to = [](real (*r)(real)) { return F([r](u16 a) { return is_nan(a) || inf(a) || zero(a) ? a : static_cast<u16>(half(copysignl(r(value(a)), value(a)))); }); };
  const auto integer = [](real (*r)(real), bool is_signed) { return F([=](u16 a) { return static_cast<u16>(to_int(r(value(a)), 16, is_signed)); }); };
  const Op ops[] = {{"frintn", 0, 0, 24, round_to(r_even), false, true}, {"frintm", 0, 0, 25, round_to(r_down), false, true},
    {"frintp", 0, 1, 24, round_to(r_up), false, true}, {"frintz", 0, 1, 25, round_to(r_zero), false, true}, {"frinta", 1, 0, 24, round_to(r_away), false, true},
    {"frintx", 1, 0, 25, round_to(r_even), false, true}, {"frinti", 1, 1, 25, round_to(r_even), false, true},
    {"fcvtns", 0, 0, 26, integer(r_even, true), true, false}, {"fcvtnu", 1, 0, 26, integer(r_even, false), true, false},
    {"fcvtms", 0, 0, 27, integer(r_down, true), true, false}, {"fcvtmu", 1, 0, 27, integer(r_down, false), true, false},
    {"fcvtas", 0, 0, 28, integer(r_away, true), true, false}, {"fcvtau", 1, 0, 28, integer(r_away, false), true, false},
    {"fcvtps", 0, 1, 26, integer(r_up, true), true, false}, {"fcvtpu", 1, 1, 26, integer(r_up, false), true, false},
    {"fcvtzs", 0, 1, 27, integer(r_zero, true), true, false}, {"fcvtzu", 1, 1, 27, integer(r_zero, false), true, false},
    {"scvtf", 0, 0, 29, [](u16 a) { return half(static_cast<int16_t>(a)); }, true, true}, {"ucvtf", 1, 0, 29, [](u16 a) { return half(a); }, true, true},
    {"fcmgt0", 0, 1, 12, [](u16 a) { return c_gt(a, 0); }, true, false}, {"fcmeq0", 0, 1, 13, [](u16 a) { return c_eq(a, 0); }, true, false},
    {"fcmlt0", 0, 1, 14, [](u16 a) { return c_gt(0, a); }, true, false}, {"fcmge0", 1, 1, 12, [](u16 a) { return c_ge(a, 0); }, true, false},
    {"fcmle0", 1, 1, 13, [](u16 a) { return c_ge(0, a); }, true, false},
    {"fabs", 0, 1, 15, [](u16 a) { return static_cast<u16>(a & 0x7fff); }, false, false}, {"fneg", 1, 1, 15, h_neg, false, false},
    {"fsqrt", 1, 1, 31, [](u16 a) { return zero(a) ? a : a & 0x8000 ? kNan : half(sqrtl(value(a))); }, false, true},
    {"frecpe", 0, 1, 29, h_recpe, true, true}, {"frsqrte", 1, 1, 29, h_rsqrte, true, true}};
  for (const Regs& r : kRegs) for (const Op& o : ops) for (int form = 0; form < (o.scalar ? 3 : 2); ++form)
    run(o.name, (form == 2 ? 0x5e780800u : 0x0e780800u | static_cast<uint32_t>(form) << 30) | o.u << 29 | o.a << 23 | o.opc << 12 | r.n << 5 | r.d,
        [=](Machine& m) { lanes(m, r.d, form == 2 ? 1 : form ? 8 : 4, [&](int i) { return o.f(m.v[r.n].h[i]); }); }, o.halves, 40);
  for (const Regs& r : {kRegs[0], kRegs[1], kRegs[5]}) for (int form = 0; form < 3; ++form) for (int u = 0; u < 2; ++u) for (int bits = 1; bits <= 16; ++bits) {
    const uint32_t w = (form == 2 ? 0x5f000000u : 0x0f000000u | static_cast<uint32_t>(form) << 30) | static_cast<uint32_t>(u) << 29 | static_cast<uint32_t>(32 - bits) << 16 | r.n << 5 | r.d;
    const int c = form == 2 ? 1 : form ? 8 : 4;
    run("cvtf fixed", w | 0xe400u, [=](Machine& m) {
      lanes(m, r.d, c, [&](int i) { return half(ldexpl(u ? static_cast<real>(m.v[r.n].h[i]) : static_cast<real>(m.v[r.n].sh[i]), -bits)); }); });
    run("fcvtz fixed", w | 0xfc00u, [=](Machine& m) {
      lanes(m, r.d, c, [&](int i) { return static_cast<u16>(to_int(r_zero(ldexpl(value(m.v[r.n].h[i]), bits)), 16, !u)); }); }, false);
  }
  for (uint32_t imm = 0; imm < 256; ++imm) for (int form = 0; form < 3; ++form) {
    const u16 v = static_cast<u16>((imm & 0x80) << 8 | (imm & 0x40 ? 0x3000 : 0x4000) | (imm & 0x3f) << 6);
    const uint32_t d = imm % 32;
    run("fmov imm", form == 2 ? 0x1ee01000u | imm << 13 | d : 0x0f00fc00u | static_cast<uint32_t>(form) << 30 | (imm >> 5) << 16 | (imm & 31) << 5 | d,
        [=](Machine& m) { lanes(m, d, form == 2 ? 1 : form ? 8 : 4, [&](int) { return v; }); }, false, 1);
  }
}

static bool holds(uint32_t cond, uint32_t nzcv) {
  const bool n = nzcv >> 31 & 1, z = nzcv >> 30 & 1, c = nzcv >> 29 & 1, v = nzcv >> 28 & 1;
  const bool r[] = {z, c, n, v, c && !z, n == v, n == v && !z, true};
  return cond >= 14 ? true : r[cond >> 1] != (cond & 1);
}
static uint32_t compared(u16 a, u16 b) {
  const real x = value(a), y = value(b);
  return x < y ? 8u << 28 : x == y ? 6u << 28 : x > y ? 2u << 28 : 3u << 28;
}

static void scalars() {
  struct Two { const char* name; uint32_t opc; std::function<u16(u16, u16)> f; };
  const Two twos[] = {{"fmul h", 0, h_mul}, {"fdiv h", 1, h_div}, {"fadd h", 2, h_add}, {"fsub h", 3, h_sub}, {"fmax h", 4, h_max}, {"fmin h", 5, h_min},
                      {"fmaxnm h", 6, h_maxnm}, {"fminnm h", 7, h_minnm}, {"fnmul h", 8, [](u16 a, u16 b) { return h_neg(h_mul(a, b)); }}};
  const auto round_to = [](real (*r)(real)) { return std::function<u16(u16)>([r](u16 a) { return is_nan(a) || inf(a) || zero(a) ? a : static_cast<u16>(half(copysignl(r(value(a)), value(a)))); }); };
  struct Single { const char* name; uint32_t opc; std::function<u16(u16)> f; };
  const Single ones[] = {{"fmov h", 0, [](u16 a) { return a; }}, {"fabs h", 1, [](u16 a) { return static_cast<u16>(a & 0x7fff); }}, {"fneg h", 2, h_neg},
    {"fsqrt h", 3, [](u16 a) { return zero(a) ? a : a & 0x8000 ? kNan : half(sqrtl(value(a))); }}, {"frintn h", 8, round_to(r_even)}, {"frintp h", 9, round_to(r_up)},
    {"frintm h", 10, round_to(r_down)}, {"frintz h", 11, round_to(r_zero)}, {"frinta h", 12, round_to(r_away)}, {"frintx h", 14, round_to(r_even)}, {"frinti h", 15, round_to(r_even)}};
  for (const Regs& r : kRegs) {
    const uint32_t regs = r.m << 16 | r.n << 5 | r.d;
    for (const Two& o : twos) run(o.name, 0x1ee00800u | o.opc << 12 | regs, [=](Machine& m) { lanes(m, r.d, 1, [&](int) { return o.f(m.v[r.n].h[0], m.v[r.m].h[0]); }); }, true, 100);
    for (const Single& o : ones) run(o.name, 0x1ee04000u | o.opc << 15 | r.n << 5 | r.d, [=](Machine& m) { lanes(m, r.d, 1, [&](int) { return o.f(m.v[r.n].h[0]); }); }, true, 100);
    for (uint32_t a : {r.d, r.n, r.m, 7u, 28u}) for (uint32_t kind = 0; kind < 4; ++kind)  // FMADD FMSUB FNMADD FNMSUB
      run("fmadd h", 0x1fc00000u | (kind >> 1) << 21 | (kind & 1) << 15 | a << 10 | regs, [=](Machine& m) {
        lanes(m, r.d, 1, [&](int) {
          const u16 n = m.v[r.n].h[0], x = m.v[a].h[0];
          return h_fma(kind >> 1 ? h_neg(x) : x, kind == 1 || kind == 2 ? h_neg(n) : n, m.v[r.m].h[0]);
        });
      }, true, 100);
    for (uint32_t signalling = 0; signalling < 2; ++signalling) {
      run("fcmp h", 0x1ee02000u | signalling << 4 | r.m << 16 | r.n << 5, [=](Machine& m) { m.nzcv = compared(m.v[r.n].h[0], m.v[r.m].h[0]); }, true, 40);
      run("fcmp h, 0", 0x1ee02008u | signalling << 4 | r.n << 5, [=](Machine& m) { m.nzcv = compared(m.v[r.n].h[0], 0); }, true, 40);
      for (uint32_t cond = 0; cond < 16; ++cond) run("fccmp h", 0x1ee00400u | signalling << 4 | cond << 12 | (cond ^ 5) | r.m << 16 | r.n << 5, [=](Machine& m) {
        m.nzcv = holds(cond, m.nzcv) ? compared(m.v[r.n].h[0], m.v[r.m].h[0]) : (cond ^ 5) << 28; });
    }
    for (uint32_t cond = 0; cond < 16; ++cond) run("fcsel h", 0x1ee00c00u | cond << 12 | regs, [=](Machine& m) {
      const u16 v = m.v[holds(cond, m.nzcv) ? r.n : r.m].h[0]; lanes(m, r.d, 1, [&](int) { return v; }); }, false);
  }
  struct To { const char* name; uint32_t mode; real (*r)(real); bool is_signed; };
  const To tos[] = {{"fcvtns", 0, r_even, true}, {"fcvtnu", 1, r_even, false}, {"fcvtas", 4, r_away, true}, {"fcvtau", 5, r_away, false}, {"fcvtps", 8, r_up, true},
    {"fcvtpu", 9, r_up, false}, {"fcvtms", 16, r_down, true}, {"fcvtmu", 17, r_down, false}, {"fcvtzs", 24, r_zero, true}, {"fcvtzu", 25, r_zero, false}};
  for (uint32_t x = 0; x < 2; ++x) for (const Regs& r : {Regs{0, 1, 0}, Regs{5, 5, 0}, Regs{30, 31, 0}, Regs{31, 0, 0}, Regs{17, 30, 0}}) {
    for (const To& o : tos) run(std::string(o.name) + " w|x, h", 0x1ee00000u | x << 31 | o.mode << 16 | r.n << 5 | r.d, [=](Machine& m) {
      if (r.d != 31) m.x[r.d] = to_int(o.r(value(m.v[r.n].h[0])), x ? 64 : 32, o.is_signed); }, true, 40);
    for (int u = 0; u < 2; ++u) run("cvtf h, w|x", 0x1ee20000u | x << 31 | static_cast<uint32_t>(u) << 16 | r.n << 5 | r.d, [=](Machine& m) {
      const uint64_t v = m.x[r.n];
      const real f = x ? (u ? static_cast<real>(v) : static_cast<real>(static_cast<int64_t>(v))) : u ? static_cast<real>(static_cast<uint32_t>(v)) : static_cast<real>(static_cast<int32_t>(v));
      lanes(m, r.d, 1, [&](int) { return half(f); }); }, true, 40);
    for (uint32_t bits : {1u, 5u, 11u, 16u, 24u, 31u, 32u, 40u, 64u}) for (uint32_t u = 0; u < 2 && bits <= (x ? 64u : 32u); ++u) {
      const uint32_t fixed = 0x1ec00000u | x << 31 | u << 16 | (64 - bits) << 10 | r.n << 5 | r.d;
      run("cvtf h, w|x, fixed", fixed | 2u << 16, [=](Machine& m) {
        const uint64_t v = m.x[r.n];
        const real f = x ? (u ? static_cast<real>(v) : static_cast<real>(static_cast<int64_t>(v))) : u ? static_cast<real>(static_cast<uint32_t>(v)) : static_cast<real>(static_cast<int32_t>(v));
        lanes(m, r.d, 1, [&](int) { return half(ldexpl(f, -static_cast<int>(bits))); }); }, true, 40);
      run("fcvtz w|x, h, fixed", fixed | 24u << 16, [=](Machine& m) {
        if (r.d != 31) m.x[r.d] = to_int(r_zero(ldexpl(value(m.v[r.n].h[0]), static_cast<int>(bits))), x ? 64 : 32, !u); }, true, 40);
    }
    run("fmov w|x, h", 0x1ee60000u | x << 31 | r.n << 5 | r.d, [=](Machine& m) { if (r.d != 31) m.x[r.d] = m.v[r.n].h[0]; });
    run("fmov h, w|x", 0x1ee70000u | x << 31 | r.n << 5 | r.d, [=](Machine& m) { const u16 v = static_cast<u16>(m.x[r.n]); lanes(m, r.d, 1, [&](int) { return v; }); }, false);
  }
}

static void integers() {
  const auto rounding = [](int64_t a, int64_t n, int64_t m, int bits, bool minus) {
    const __int128 p = static_cast<__int128>(n) * m * 2, sum = (static_cast<__int128>(a) << bits) + (minus ? -p : p) + (static_cast<__int128>(1) << (bits - 1));
    const __int128 r = sum >> bits, top = (static_cast<__int128>(1) << (bits - 1)) - 1;
    return static_cast<int64_t>(r > top ? top : r < -top - 1 ? -top - 1 : r);
  };
  for (const Regs& r : kRegs) {
    const uint32_t nd = r.n << 5 | r.d;
    for (int minus = 0; minus < 2; ++minus) for (int form = 0; form < 3; ++form) for (int wide = 0; wide < 2; ++wide) {
      const uint32_t base = (form == 2 ? 0x50000000u : static_cast<uint32_t>(form) << 30) | static_cast<uint32_t>(wide ? 2 : 1) << 22;
      const auto model = [=](uint32_t vm, int index) { return [=](Machine& m) {
        const Vec d = m.v[r.d], n = m.v[r.n], e = m.v[vm];
        Vec out{};
        const int c = form == 2 ? 1 : (form ? 8 : 4) >> wide;
        for (int i = 0; i < c; ++i) {
          const int k = index < 0 ? i : index;
          if (wide) out.ss[i] = static_cast<int32_t>(rounding(d.ss[i], n.ss[i], e.ss[k], 32, minus));
          else out.sh[i] = static_cast<int16_t>(rounding(d.sh[i], n.sh[i], e.sh[k], 16, minus));
        }
        m.v[r.d] = out;
      }; };
      run("sqrdmlah", 0x2e008400u | base | static_cast<uint32_t>(minus) << 11 | r.m << 16 | nd, model(r.m, -1), false, 40);
      for (uint32_t index = 0; index < (wide ? 4u : 8u); ++index) {
        const uint32_t vm = wide ? r.m : r.m & 15;
        const uint32_t place = wide ? (index >> 1) << 11 | (index & 1) << 21 | vm << 16 : (index >> 2) << 11 | (index & 3) << 20 | vm << 16;
        run("sqrdmlah elem", 0x2f00d000u | base | static_cast<uint32_t>(minus) << 13 | place | nd, model(vm, static_cast<int>(index)), false);
      }
    }
    for (int u = 0; u < 2; ++u) for (int q = 0; q < 2; ++q) for (int index = -1; index < 4; ++index) {
      const uint32_t w = index < 0 ? 0x0e809400u : 0x0f80e000u | static_cast<uint32_t>(index >> 1) << 11 | static_cast<uint32_t>(index & 1) << 21;
      run("dot", w | static_cast<uint32_t>(u << 29 | q << 30) | r.m << 16 | nd, [=](Machine& m) {
        const Vec d = m.v[r.d], n = m.v[r.n], e = m.v[r.m];
        Vec out{};
        for (int i = 0; i < (q ? 4 : 2); ++i) {
          const int k = index < 0 ? i : index;
          int sum = 0;
          for (int j = 0; j < 4; ++j) sum += u ? n.b[4 * i + j] * e.b[4 * k + j] : n.sb[4 * i + j] * e.sb[4 * k + j];
          out.s[i] = d.s[i] + static_cast<uint32_t>(sum);
        }
        m.v[r.d] = out;
      }, false);
    }
  }
}

static void forms(bool hardware) {
  g_hardware = hardware;
  g_cases = 0;
  if (!g_code) g_code = static_cast<uint8_t*>(mmap(nullptr, kCode, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  three_operands();
  one_operand();
  scalars();
  integers();
  // Neighbours in the encoding, which Armv8.0 has or which are something else again.
  for (uint32_t w : {0x1ee24000u, 0x1ee2c000u, 0x1e23c000u, 0x0e217800u, 0x4e20d400u, 0x4e60d400u, 0x1e202820u, 0x1e7e0000u, 0x1e634000u, 0x5e020400u,
                     0x0e208000u, 0x2e60b400u, 0x4f001000u | 2u << 22, 0x38bfc000u, 0x9ac03000u, 0xdac10000u, 0xce000000u, 0x4e80a400u, 0xd503201fu, 0u})
    expect(!stubs::known(w), "another instruction is left alone");
  if (hardware) printf("ok model: %d instructions as this processor does them\n", g_cases);
  else printf("%s forms: %d instructions, largest stub %zu bytes\n", failures ? "--" : "ok", g_cases, g_largest);
}

// ---- code as a compiler makes it ----
#define FP16 __attribute__((noinline, target("arch=armv8.2-a+fp16+dotprod")))
FP16 static void blend(float16_t* to, const float16_t* a, const float16_t* b, float t, int n) {
  const float16x8_t k = vdupq_n_f16(static_cast<float16_t>(t));
  for (int i = 0; i < n; i += 8) {
    const float16x8_t x = vld1q_f16(a + i), y = vld1q_f16(b + i);
    const float16x8_t mixed = vfmaq_f16(x, vsubq_f16(y, x), k);
    vst1q_f16(to + i, vminq_f16(vmaxq_f16(mixed, vdupq_n_f16(0)), vdupq_n_f16(1)));
  }
}
FP16 static int to_byte(__fp16 v) {
  const _Float16 h = static_cast<_Float16>(v), scaled = h * static_cast<_Float16>(255) + static_cast<_Float16>(0.5);
  return scaled > static_cast<_Float16>(200) ? static_cast<int>(scaled) + 1000 : static_cast<int>(scaled);
}
FP16 static uint32_t dots(const uint8_t* a, const uint8_t* b) {
  return vaddvq_u32(vdotq_u32(vdupq_n_u32(0), vld1q_u8(a), vld1q_u8(b)));
}
static void traps() {
  if (has_all()) return void(printf("-- traps: this processor has the instructions\n"));
  catch_traps();
  float16_t a[64], b[64], to[64];
  for (int i = 0; i < 64; ++i) a[i] = static_cast<float16_t>(i / 50.0f - 0.2f), b[i] = static_cast<float16_t>(1.1f - i / 70.0f);
  uint64_t first = 0;
  bool ok = true;
  for (int round = 0; round < 3; ++round) {
    const uint64_t before = g_traps;
    blend(to, a, b, 0.3f, 64);
    const float16_t t = static_cast<float16_t>(0.3f);
    for (int i = 0; i < 64; ++i) {
      u16 x, y, k, got;
      memcpy(&x, a + i, 2), memcpy(&y, b + i, 2), memcpy(&k, &t, 2), memcpy(&got, to + i, 2);
      ok &= got == h_min(h_max(h_fma(x, h_sub(y, x), k), 0), 0x3c00);
    }
    for (int i = 0; i < 64; ++i) {
      u16 x;
      memcpy(&x, to + i, 2);
      const u16 s = h_add(h_mul(x, half(255)), 0x3800);
      ok &= to_byte(to[i]) == static_cast<int>(truncl(value(s))) + (value(s) > 200 ? 1000 : 0);
    }
    uint8_t p[16], q[16];
    uint32_t sum = 0;
    for (int i = 0; i < 16; ++i) p[i] = static_cast<uint8_t>(i * 17), q[i] = static_cast<uint8_t>(255 - i), sum += p[i] * q[i];
    ok &= dots(p, q) == sum;
    if (!round) first = g_traps - before;
    else expect(g_traps == before, "no trap the second time");
  }
  expect(ok, "a compiler's code gives the model's results");
  expect(first == g_sites.rewritten() && first > 5, "one trap for each site");
  printf("%s traps: %" PRIu64 " sites\n", failures ? "--" : "ok", first);
}

// ---- speed ----
template <class F>
static double best(int count, F f) {
  double d = 1e9;
  for (int i = 0; i < 5; ++i) {
    timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    f(count);
    clock_gettime(CLOCK_MONOTONIC, &b);
    const double t = (static_cast<double>(b.tv_sec - a.tv_sec) * 1e9 + static_cast<double>(b.tv_nsec - a.tv_nsec)) / count;
    if (t < d) d = t;
  }
  return d;
}
#define TIME(text, code) \
  printf("  %-22s %6.1f ns\n", text, best(300000, [](int n) { for (int i = 0; i < n; ++i) asm volatile(".arch_extension fp16\n.arch_extension dotprod\n" code ::: "v0", "x9", "cc"); }))
static void speed() {
  if (!has_all()) catch_traps();
  printf("speed, each:\n");
  TIME("fadd h", "fadd h0, h1, h2");
  TIME("fmadd h", "fmadd h0, h1, h2, h3");
  TIME("ucvtf h, w", "ucvtf h0, w9");
  TIME("fmov w, h", "fmov w9, h1");
  TIME("fcmp h", "fcmp h1, h2");
  TIME("fadd 8h", "fadd v0.8h, v1.8h, v2.8h");
  TIME("fmul 8h", "fmul v0.8h, v1.8h, v2.8h");
  TIME("fmla 8h", "fmla v0.8h, v1.8h, v2.8h");
  TIME("fmla 8h, element", "fmla v0.8h, v1.8h, v2.h[3]");
  TIME("udot 16b", "udot v0.4s, v1.16b, v2.16b");
  TIME("(fmla 4s, no stub)", "fmla v0.4s, v1.4s, v2.4s");
}

int main(int argc, char** argv) {
  const char* only = argc > 1 ? argv[1] : "";
  const auto wanted = [&](const char* name) { return !*only || !strcmp(only, name); };
  setvbuf(stdout, nullptr, _IOLBF, 0);
  printf("this processor %s FEAT_FP16, FEAT_RDM and FEAT_DotProd\n", has_all() ? "has" : "does not have all of");
  if (wanted("forms")) {
    if (has_all()) forms(true);
    forms(false);
  }
  if (wanted("traps")) traps();
  if (wanted("speed")) speed();
  printf("%s\n", failures ? "FAILED" : "done");
  return failures ? 1 : 0;
}
