// SPDX-License-Identifier: GPL-3.0-or-later

// Host test of the stubs for Armv8.1's atomic instructions (kernel/lse.h, docs/lse.md), run on an
// arm64 device:
//   lsetest [forms|traps|threads|speed]    all of them without an argument
// forms    every instruction in every size and order, with registers that coincide: its stub against
//          a model written from the Arm ARM. Where the processor has FEAT_LSE, the instruction itself
//          is held against the same model, so that the model is checked too.
// traps    real instructions, on a processor without FEAT_LSE: SIGILL, the stub, the rewritten site.
// threads  the same from many threads and two processes at once, on shared counters and locks.
// speed    what one costs.
#include <asm/hwcap.h>
#include <signal.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#include "../../kernel/lse.h"
#include "../../kernel/pacga.h"
#include "stubtraps.h"

using namespace idroid;

static std::atomic<int> failures{0};
static void expect(bool ok, const char* what) {
  if (ok) return;
  fprintf(stderr, "FAIL %s\n", what);
  ++failures;
}
static bool has_lse() { return getauxval(AT_HWCAP) & HWCAP_ATOMICS; }

// ---- the instructions ----
static uint32_t ld_op(uint32_t size, uint32_t ar, uint32_t opc, uint32_t s, uint32_t n, uint32_t t) {
  return size << 30 | 0x38200000u | ar << 22 | s << 16 | opc << 12 | n << 5 | t;
}
static uint32_t swp(uint32_t size, uint32_t ar, uint32_t s, uint32_t n, uint32_t t) {
  return size << 30 | 0x38208000u | ar << 22 | s << 16 | n << 5 | t;
}
static uint32_t cas(uint32_t size, uint32_t ar, uint32_t s, uint32_t n, uint32_t t) {
  return size << 30 | 0x08a07c00u | (ar >> 1) << 22 | (ar & 1) << 15 | s << 16 | n << 5 | t;
}
static uint32_t casp(uint32_t x, uint32_t ar, uint32_t s, uint32_t n, uint32_t t) {
  return x << 30 | 0x08207c00u | (ar >> 1) << 22 | (ar & 1) << 15 | s << 16 | n << 5 | t;
}

// ---- the model: what the instruction does to the registers and the 16 bytes at its address ----
struct Machine {
  uint64_t x[32];  // x[31] is the stack pointer
  uint64_t mem[2];
};

static uint64_t reg(const Machine& m, uint32_t r) { return r == 31 ? 0 : m.x[r]; }
static void set(Machine& m, uint32_t r, uint64_t v) { if (r != 31) m.x[r] = v; }

static void model(Machine& m, uint32_t w) {
  const uint32_t rs = w >> 16 & 31, rt = w & 31;
  if ((w & 0xbf000000u) == 0x08000000u && !(w >> 23 & 1)) {  // CASP
    if (w >> 30 & 1) {
      const uint64_t a = m.mem[0], b = m.mem[1];
      if (a == reg(m, rs) && b == reg(m, rs + 1)) {
        const uint64_t c = reg(m, rt), d = reg(m, rt + 1);
        m.mem[0] = c, m.mem[1] = d;
      }
      set(m, rs, a), set(m, rs + 1, b);
    } else {
      const uint32_t a = static_cast<uint32_t>(m.mem[0]), b = static_cast<uint32_t>(m.mem[0] >> 32);
      if (a == static_cast<uint32_t>(reg(m, rs)) && b == static_cast<uint32_t>(reg(m, rs + 1)))
        m.mem[0] = (reg(m, rt) & 0xffffffffu) | reg(m, rt + 1) << 32;
      set(m, rs, a), set(m, rs + 1, b);
    }
    return;
  }
  const unsigned bits = 8u << (w >> 30);
  const uint64_t mask = bits == 64 ? ~0ull : (1ull << bits) - 1;
  const uint64_t old = m.mem[0] & mask, s = reg(m, rs) & mask, t = reg(m, rt) & mask;
  const auto extend = [&](uint64_t v) { return static_cast<int64_t>(v << (64 - bits)) >> (64 - bits); };
  const auto store = [&](uint64_t v) { m.mem[0] = (m.mem[0] & ~mask) | (v & mask); };
  if ((w & 0x3f000000u) == 0x08000000u) {  // CAS
    if (old == s) store(t);
    set(m, rs, old);
    return;
  }
  if (w >> 15 & 1) store(s);  // SWP
  else switch (w >> 12 & 7) {
    case 0: store(old + s); break;
    case 1: store(old & ~s); break;
    case 2: store(old ^ s); break;
    case 3: store(old | s); break;
    case 4: store(extend(old) > extend(s) ? old : s); break;
    case 5: store(extend(old) < extend(s) ? old : s); break;
    case 6: store(old > s ? old : s); break;
    case 7: store(old < s ? old : s); break;
  }
  set(m, rt, old);
}

// ---- running one instruction with every register given ----
static uint32_t pair(bool load, uint32_t t, uint32_t t2, uint32_t n, int off) {
  return (load ? 0xa9400000u : 0xa9000000u) | (static_cast<uint32_t>(off / 8) & 0x7f) << 15 | t2 << 10 | n << 5 | t;
}
static uint32_t single(bool load, uint32_t t, uint32_t n, int off) {
  return (load ? 0xf9400000u : 0xf9000000u) | static_cast<uint32_t>(off / 8) << 10 | n << 5 | t;
}

// The table: x0-x30, sp after, nzcv, [33] the address of the stack's operand, [34] a canary, and
// [40..55] the red zone after.
enum : int { kSpAfter = 31, kNzcv = 32, kStack = 33, kCanary = 34, kRed = 40, kTable = 64 };
constexpr uint32_t kFrame = 160;  // x19-x30, the table's address, scratch, and 16 bytes at sp

static uint8_t* g_code;
constexpr size_t kCode = 0x4000, kStubAt = 0x1000, kRunAt = 0x2000;

static bool writable(bool on) {
  if (mprotect(g_code, kCode, on ? PROT_READ | PROT_WRITE : PROT_READ | PROT_EXEC) != 0) return perror("mprotect"), false;
  if (!on) __builtin___clear_cache(reinterpret_cast<char*>(g_code), reinterpret_cast<char*>(g_code + kCode));
  return true;
}

// Emits void run(uint64_t* table); returns where its instruction is. The 16 bytes at sp are the
// operand of an instruction whose address register is sp.
static size_t emit_run(uint32_t* w, uint32_t insn) {
  size_t n = 0;
  w[n++] = 0xd10003ffu | kFrame << 10;
  for (uint32_t r = 19; r <= 29; r += 2) w[n++] = pair(false, r, r + 1, 31, 16 + 8 * (r - 19));
  w[n++] = single(false, 0, 31, 112);
  w[n++] = single(true, 1, 0, 8 * kStack), w[n++] = pair(true, 2, 3, 1, 0), w[n++] = pair(false, 2, 3, 31, 0);
  w[n++] = single(true, 1, 0, 8 * kCanary);
  for (int off = -16; off >= -128; off -= 16) w[n++] = pair(false, 1, 1, 31, off);
  w[n++] = single(true, 1, 0, 8 * kNzcv);
  w[n++] = 0xd51b4201u;
  for (uint32_t r = 1; r <= 30; ++r) if (r != 18) w[n++] = single(true, r, 0, 8 * r);
  w[n++] = single(true, 0, 0, 0);
  const size_t site = n;
  w[n++] = insn;
  w[n++] = pair(false, 0, 1, 31, 128);
  w[n++] = single(true, 0, 31, 112);
  for (uint32_t r = 2; r <= 30; ++r) if (r != 18) w[n++] = single(false, r, 0, 8 * r);
  w[n++] = pair(true, 2, 3, 31, 128), w[n++] = pair(false, 2, 3, 0, 0);
  w[n++] = 0x910003e2u, w[n++] = single(false, 2, 0, 8 * kSpAfter);
  w[n++] = 0xd53b4202u, w[n++] = single(false, 2, 0, 8 * kNzcv);
  for (int i = 0; i < 8; ++i) w[n++] = pair(true, 2, 3, 31, -128 + 16 * i), w[n++] = pair(false, 2, 3, 0, 8 * (kRed + 2 * i));
  w[n++] = single(true, 1, 0, 8 * kStack), w[n++] = pair(true, 2, 3, 31, 0), w[n++] = pair(false, 2, 3, 1, 0);
  for (uint32_t r = 19; r <= 29; r += 2) w[n++] = pair(true, r, r + 1, 31, 16 + 8 * (r - 19));
  w[n++] = 0x910003ffu | kFrame << 10;
  w[n++] = 0xd65f03c0u;
  return site;
}

static size_t g_largest;

// hardware: the instruction itself, not its stub.
static bool run_case(uint32_t insn, bool hardware, std::mt19937_64& rng) {
  const uint32_t rs = insn >> 16 & 31, rn = insn >> 5 & 31, rt = insn & 31;
  if (!writable(true)) return false;
  auto* run = reinterpret_cast<uint32_t*>(g_code + kRunAt);
  const size_t at = emit_run(run, insn);
  if (!hardware) {
    const uint64_t site = reinterpret_cast<uint64_t>(run + at), stub_at = reinterpret_cast<uint64_t>(g_code + kStubAt);
    uint32_t stub[lse::kStubBytes / 4 + 8];
    const size_t size = lse::emit_stub(stub, stub_at, site, insn);
    if (size > g_largest) g_largest = size;
    if (!size || size > lse::kStubBytes || !pacga::encode_b(site, stub_at, &run[at])) {
      fprintf(stderr, "FAIL %08x: stub of %zu bytes\n", insn, size);
      return ++failures, false;
    }
    memcpy(g_code + kStubAt, stub, size);
  }
  if (!writable(false)) return false;

  alignas(16) uint64_t mem[2];
  bool ok = true;
  for (int round = 0; round < 6; ++round) {
    Machine m;
    for (auto& v : m.x) v = rng();
    for (auto& v : m.mem) v = rng();
    // Values close together, and equal ones, so that comparisons go both ways and CAS succeeds.
    if (round & 1) for (auto& v : m.x) v = m.mem[0] + (rng() & 3) - 1;
    if (round & 2) set(m, rs, m.mem[0] ^ (insn >> 30 == 3 ? 0 : rng() << 32 << (insn >> 30 == 2 ? 0 : 0))), set(m, rs + 1 > 31 ? 31 : rs + 1, m.mem[1]);
    if (round == 3 && (insn & 0xff000000u) == 0x08000000u) set(m, rs, m.mem[0] & 0xffffffff), set(m, rs + 1, m.mem[0] >> 32);
    if (round == 4) set(m, rs, 0x8000000080008080ull), m.mem[0] = 0x7fffffff7fff7f7full;
    if (rn != 31) m.x[rn] = reinterpret_cast<uint64_t>(mem);
    memcpy(mem, m.mem, sizeof mem);

    uint64_t t[kTable] = {};
    memcpy(t, m.x, 31 * 8);
    const uint64_t flags = (rng() & 15) << 28, canary = rng();
    // With sp as the address, the operand is copied to the stack and back.
    uint64_t unused[2] = {};
    t[kNzcv] = flags, t[kStack] = reinterpret_cast<uint64_t>(rn == 31 ? mem : unused), t[kCanary] = canary;
    reinterpret_cast<void (*)(uint64_t*)>(run)(t);
    model(m, insn);
    bool good = mem[0] == m.mem[0] && mem[1] == m.mem[1] && t[kNzcv] == flags;
    for (int r = 0; r <= 30; ++r) if (r != 18) good &= t[r] == m.x[r];
    for (int i = 0; i < 16; ++i) good &= t[kRed + i] == canary;
    if (!good) {
      fprintf(stderr, "FAIL %08x (%s, s%u n%u t%u) round %d: mem %" PRIx64 " %" PRIx64 " for %" PRIx64 " %" PRIx64 ", xt %" PRIx64 " for %" PRIx64 "\n",
              insn, hardware ? "hardware" : "stub", rs, rn, rt, round, mem[0], mem[1], m.mem[0], m.mem[1], t[rt], m.x[rt]);
      ++failures;
      ok = false;
      break;
    }
  }
  return ok;
}

static void forms(bool hardware) {
  std::mt19937_64 rng(7);
  g_code = static_cast<uint8_t*>(mmap(nullptr, kCode, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  int cases = 0;
  const auto one = [&](uint32_t insn) {
    expect(lse::is_lse(insn), "an LSE instruction is taken for one");
    if (failures < 20) run_case(insn, hardware, rng), ++cases;
  };
  const uint32_t rs[] = {0, 1, 3, 9, 17, 29, 30, 31}, rn[] = {0, 1, 2, 9, 16, 30, 31}, rt[] = {0, 1, 2, 9, 17, 28, 30, 31};
  for (uint32_t size = 0; size < 4; ++size)
    for (uint32_t ar = 0; ar < 4; ++ar)
      for (uint32_t s : rs) for (uint32_t n : rn) for (uint32_t t : rt) {
        // With an address in a result register the instruction is fine; as an operand it is too.
        for (uint32_t opc = 0; opc < 8; ++opc) one(ld_op(size, ar, opc, s, n, t));
        one(swp(size, ar, s, n, t));
        one(cas(size, ar, s, n, t));
      }
  for (uint32_t x = 0; x < 2; ++x)
    for (uint32_t ar = 0; ar < 4; ++ar)
      for (uint32_t s : {0u, 2u, 4u, 16u, 28u, 30u}) for (uint32_t n : {0u, 1u, 3u, 9u, 16u, 31u}) for (uint32_t t : {0u, 2u, 6u, 16u, 28u, 30u}) {
        if ((s | 1) >= 18 && s <= 18) continue;
        one(casp(x, ar, s, n, t));
      }
  // Neighbours in the encoding that are something else.
  for (uint32_t w : {0x38bfc000u, 0xf8bfc020u, 0x08dffc00u, 0x885ffc00u, 0x88007c00u, 0xc87f0400u, 0xf8200400u, 0xf8400c00u, 0x3ca00000u})
    expect(!lse::is_lse(w), "another instruction is left alone");
  if (hardware) printf("ok model: %d instructions as this processor does them\n", cases);
  else printf("ok forms: %d instructions, largest stub %zu bytes\n", cases, g_largest);
}

// ---- real instructions ----
#define LSE __attribute__((noinline, target("lse")))
LSE static uint64_t add64(uint64_t* p, uint64_t v) { uint64_t o; asm volatile("ldaddal %1, %0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static uint32_t add32(uint32_t* p, uint32_t v) { uint32_t o; asm volatile("ldadd %w1, %w0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static uint32_t add16(uint16_t* p, uint32_t v) { uint32_t o; asm volatile("ldaddlh %w1, %w0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static uint32_t trap16(uint16_t* p, uint32_t v) { uint32_t o; asm volatile("ldaddlh %w1, %w0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static uint32_t add8(uint8_t* p, uint32_t v) { uint32_t o; asm volatile("ldaddab %w1, %w0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static uint64_t swap64(uint64_t* p, uint64_t v) { uint64_t o; asm volatile("swpal %1, %0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static uint64_t umax64(uint64_t* p, uint64_t v) { uint64_t o; asm volatile("ldumax %1, %0, [%2]" : "=r"(o) : "r"(v), "r"(p) : "memory"); return o; }
LSE static bool cas64(uint64_t* p, uint64_t& want, uint64_t v) {
  uint64_t o = want;
  asm volatile("casal %0, %1, [%2]" : "+r"(o) : "r"(v), "r"(p) : "memory");
  const bool ok = o == want;
  want = o;
  return ok;
}
LSE static uint32_t lock32(uint32_t* p) { uint32_t o; asm volatile("ldseta %w1, %w0, [%2]" : "=r"(o) : "r"(1u), "r"(p) : "memory"); return o; }
LSE static void unlock32(uint32_t* p) { asm volatile("stclrl %w0, [%1]" : : "r"(1u), "r"(p) : "memory"); }
LSE static bool cas128(uint64_t* p, uint64_t* want, uint64_t a, uint64_t b) {
  register uint64_t w0 asm("x4") = want[0];
  register uint64_t w1 asm("x5") = want[1];
  register uint64_t n0 asm("x6") = a;
  register uint64_t n1 asm("x7") = b;
  asm volatile("caspal x4, x5, x6, x7, [%4]" : "+r"(w0), "+r"(w1) : "r"(n0), "r"(n1), "r"(p) : "memory");
  const bool ok = w0 == want[0] && w1 == want[1];
  want[0] = w0, want[1] = w1;
  return ok;
}

static void traps() {
  if (has_lse()) return void(printf("-- traps: this processor has the instructions\n"));
  catch_traps();
  uint64_t v = 5;
  const uint64_t before = g_traps, rewritten = g_sites.rewritten();
  const int kept = g_sites.kept();
  expect(add64(&v, 3) == 5 && v == 8, "ldaddal after a trap");
  expect(add64(&v, 3) == 8 && v == 11, "ldaddal through the branch");
  expect(g_traps - before == 1 && g_sites.rewritten() - rewritten == 1, "one trap for one site");
  // A site whose bytes must stay (corecrypto's): it traps each time and takes the same stub.
  g_rewrite = false;
  uint8_t c = 250;
  for (int i = 0; i < 10; ++i) add8(&c, 1);
  expect(c == 4 && g_traps - before == 11 && g_sites.kept() - kept == 1 && g_sites.rewritten() - rewritten == 1,
         "a site kept as it is");
  g_rewrite = true;
  for (int i = 0; i < 10; ++i) add8(&c, 1);
  expect(c == 14 && g_traps - before == 12 && g_sites.rewritten() - rewritten == 2, "and rewritten once it may be");
  printf("ok traps\n");
}

// ---- many at once ----
constexpr int kColdSites = 3000;
struct Shared {
  alignas(64) uint64_t n64, mixed, sum_cas, top;
  alignas(64) uint32_t n32;
  uint16_t n16;
  uint8_t n8;
  alignas(64) uint32_t lock;
  uint64_t guarded, guarded2;
  alignas(64) uint64_t wide[2];
  alignas(64) uint64_t token;
  alignas(64) uint64_t cold;
  std::atomic<uint64_t> torn, tokens;
};

static void work(Shared* s, int rounds, uint32_t (*cold)(uint64_t*)) {
  if (cold) cold(&s->cold);
  uint64_t tokens = 0;
  for (int i = 0; i < rounds; ++i) {
    add64(&s->n64, 1), add32(&s->n32, 1), add16(&s->n16, 1), add8(&s->n8, 1);
    // One counter by LSE and by ikernel's own kind of atomics.
    if (i & 1) add64(&s->mixed, 1);
    else __atomic_fetch_add(&s->mixed, 1, __ATOMIC_SEQ_CST);
    uint64_t want = __atomic_load_n(&s->sum_cas, __ATOMIC_RELAXED);
    while (!cas64(&s->sum_cas, want, want + 3)) {}
    umax64(&s->top, static_cast<uint64_t>(i));
    while (lock32(&s->lock) & 1) sched_yield();
    s->guarded += 1;
    if (s->guarded2 + 1 != s->guarded) ++s->torn;
    s->guarded2 += 1;
    unlock32(&s->lock);
    uint64_t pair[2] = {0, 0};
    while (!cas128(s->wide, pair, pair[0] + 1, ~(pair[0] + 1))) {
      if (pair[1] != ~pair[0]) ++s->torn;
    }
    tokens += swap64(&s->token, 1);  // each 1 put in comes out once
  }
  s->tokens += tokens;
}

static void threads(int n, int rounds) {
  if (!has_lse()) catch_traps();
  auto* s = static_cast<Shared*>(mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
  new (s) Shared{};
  s->wide[1] = ~0ull;
  // Code no thread has run yet: all of them meet each site's first trap together.
  const size_t bytes = (kColdSites * 4 + 8 + 4095) & ~4095ull;
  auto* code = static_cast<uint32_t*>(mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  code[0] = 0xd2800021u;  // mov x1, #1
  for (int i = 1; i <= kColdSites; ++i) code[i] = ld_op(3, 3, 0, 1, 0, 2);
  code[kColdSites + 1] = 0xd65f03c0u;
  mprotect(code, bytes, PROT_READ | PROT_EXEC);
  __builtin___clear_cache(reinterpret_cast<char*>(code), reinterpret_cast<char*>(code) + bytes);
  const auto cold = reinterpret_cast<uint32_t (*)(uint64_t*)>(code);

  const uint64_t before = g_traps, rewritten = g_sites.rewritten();
  const auto crowd = [&] {
    std::vector<std::thread> all;
    for (int i = 0; i < n; ++i) all.emplace_back(work, s, rounds, cold);
    for (auto& t : all) t.join();
  };
  const pid_t child = fork();
  alarm(30);  // a lost update can leave a lock held for good
  if (child == 0) {
    crowd();
    _exit(0);
  }
  crowd();
  int status = 0;
  waitpid(child, &status, 0);
  alarm(0);
  expect(status == 0, "the second process");
  const uint64_t total = 2ull * static_cast<uint64_t>(n) * static_cast<uint64_t>(rounds);
  expect(s->n64 == total, "64-bit additions");
  expect(s->n32 == static_cast<uint32_t>(total), "32-bit additions");
  expect(s->n16 == static_cast<uint16_t>(total), "16-bit additions");
  expect(s->n8 == static_cast<uint8_t>(total), "8-bit additions");
  expect(s->mixed == total, "additions of both kinds");
  expect(s->sum_cas == 3 * total, "compare and swap");
  expect(s->top == static_cast<uint64_t>(rounds) - 1, "maximum");
  expect(s->guarded == total && s->guarded2 == total && s->lock == 0, "a lock keeps the others out");
  expect(s->wide[0] == total && s->wide[1] == ~total, "128-bit compare and swap");
  expect(s->torn == 0, "nothing was seen half done");
  expect(s->tokens + s->token == total, "swap");
  expect(s->cold == 2ull * static_cast<uint64_t>(n) * kColdSites, "sites met by all at once");
  printf("ok threads: 2 processes of %d, %d rounds; here %" PRIu64 " traps for %" PRIu64 " sites, %d regions\n", n, rounds,
         g_traps - before, g_sites.rewritten() - rewritten, g_sites.regions());
}

// ---- speed ----
static double ns_each(int count, void (*f)(int)) {
  timespec a, b;
  clock_gettime(CLOCK_MONOTONIC, &a);
  f(count);
  clock_gettime(CLOCK_MONOTONIC, &b);
  return (static_cast<double>(b.tv_sec - a.tv_sec) * 1e9 + static_cast<double>(b.tv_nsec - a.tv_nsec)) / count;
}
static uint64_t g_word;
static void speed() {
  if (!has_lse()) catch_traps();
  add64(&g_word, 1);
  const auto best = [](int count, void (*f)(int)) {
    double d = 1e9;
    for (int i = 0; i < 5; ++i) { const double t = ns_each(count, f); if (t < d) d = t; }
    return d;
  };
  const double site = best(2000000, [](int n) { for (int i = 0; i < n; ++i) add64(&g_word, 1); });
  const double plain = best(2000000, [](int n) {
    for (int i = 0; i < n; ++i) {
      uint64_t o, t; uint32_t s;
      asm volatile("1: ldaxr %0, [%3]\n add %1, %0, #1\n stlxr %w2, %1, [%3]\n cbnz %w2, 1b" : "=&r"(o), "=&r"(t), "=&r"(s) : "r"(&g_word) : "memory");
    }
  });
  printf("speed: LSE instruction here %.1f ns, a load/store-exclusive loop %.1f ns", site, plain);
  if (!has_lse()) {
    g_rewrite = false;
    const double trap = best(100000, [](int n) { for (int i = 0; i < n; ++i) trap16(reinterpret_cast<uint16_t*>(&g_word), 1); });
    g_rewrite = true;
    printf(", trapping each time %.0f ns", trap);
  }
  printf("\n");
}

int main(int argc, char** argv) {
  const char* only = argc > 1 ? argv[1] : "";
  const auto wanted = [&](const char* name) { return !*only || !strcmp(only, name); };
  printf("this processor %s FEAT_LSE\n", has_lse() ? "has" : "does not have");
  if (wanted("forms")) {
    if (has_lse()) forms(true);
    forms(false);
  }
  if (wanted("traps")) traps();
  if (wanted("threads")) threads(8, 20000);
  if (wanted("speed")) speed();
  printf("%s\n", failures ? "FAILED" : "done");
  return failures ? 1 : 0;
}
