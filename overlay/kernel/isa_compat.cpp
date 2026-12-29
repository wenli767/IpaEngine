// SPDX-License-Identifier: GPL-3.0-or-later

#include "ipa_experiment.h"
#include "ipa_perf_guest.h"
#include "isa_compat.h"
#include "jit_pauth.h"
#include "jscvt_calc.h"
#include "jscvt_stub.h"

#include <asm/sigcontext.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/auxv.h>
#include <sys/random.h>
#include <sys/uio.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

#include "loader.h"
#include "lazy.h"
#include "memobj.h"
#include "lock.h"
#include "log.h"
#include "old_cpu.h"
#include "pacga.h"
#include "plain_forms.h"
#include "vm.h"

namespace idroid::isa_compat {
namespace {

bool g_fast_convert = false;
bool g_native_jscvt = true;
bool g_jscvt, g_address_pac, g_generic_pac, g_rcpc, g_sha3;
std::atomic<bool> g_cntpct{false};
bool g_pacga_stubs = true;
bool g_soft_pacga = false;
std::array<uint64_t, 2> g_generic_key;

fpsimd_context* fp_context(mcontext_t& m) {
  auto* p = m.__reserved;
  auto* end = p + sizeof m.__reserved;
  while (static_cast<size_t>(end - p) >= sizeof(_aarch64_ctx)) {
    auto* header = reinterpret_cast<_aarch64_ctx*>(p);
    if (header->size < sizeof *header || (header->size & 15) || header->size > end - p)
      break;
    if (header->magic == FPSIMD_MAGIC && header->size == sizeof(fpsimd_context))
      return reinterpret_cast<fpsimd_context*>(p);
    p += header->size;
  }
  return nullptr;
}

// FJCVTZS truncates toward zero modulo 2^32. The Z flag records whether the
// signed conversion was exact, with negative zero treated as inexact.
bool jscvt(mcontext_t& m, uint32_t insn) {
  auto* fp = fp_context(m);
  if (!fp) return false;
  const auto r = jscvt_calc::evaluate(fp->vregs[(insn >> 5) & 31], fp->fpcr);
  if (!r.supported) return false; // Preserve alternate modes and trapping exception behavior.
  fp->fpsr |= r.exception;
  if ((insn & 31) != 31) m.regs[insn & 31] = r.value;
  m.pstate = (m.pstate & ~0xf0000000ull) | (r.exact ? 1ull << 30 : 0);
  m.pc += 4;
  return true;
}

// Software PACGA yields a keyed 32-bit code in the upper half of the result
// (kernel/pacga.cpp). Keep the key across guest forks so related processes compute the
// same code; the stubs that replace a trapping PACGA read this same key (patch_pacga).
uint64_t generic_code(uint64_t pointer, uint64_t modifier) {
  return pacga::code(g_generic_key.data(), pointer, modifier);
}

// PACGA Xd, Xn, Xm|SP.
bool generic_pac(mcontext_t& m, unsigned rm, unsigned rn, unsigned rd) {
  if (rd != 31) m.regs[rd] = generic_code(rn == 31 ? 0 : m.regs[rn], rm == 31 ? m.sp : m.regs[rm]);
  m.pc += 4;
  return true;
}

// ---- traps replaced by plain instructions ----
//
// Each instruction the processor lacks costs a signal and its return, some microseconds, every
// time. The shared cache has its plain forms already (tools/fwprep/cache.go); the programs, their
// frameworks and the GPU's Metal bundle have not, and nearly every function of theirs returns with
// one. So the first trap in a page of such an image rewrites the page: only the pages that run are
// copied, and only what the Mach-O header calls instructions is looked at. PACGA and FJCVTZS have no
// plain form and go on being done in software.
plain_forms::CodeRanges g_ranges;
Lock g_ranges_lock;
jit_pauth::Table g_jit;
bool g_jit_enabled = false, g_jit_requested = false;
bool g_jit_reported = false;
uint64_t g_jit_miss_samples = 0;
uint64_t g_jit_patches = 0;
std::atomic<uint64_t> g_jit_max_events{0};

// This is used only from ordinary Mach VM calls, never the ISA signal handler.
// Query host VMAs rather than memobj::region(), which can synthesize current
// rights for noted anonymous regions. Require whole-view shared backing.
bool read_jit_view(uint64_t addr, uint64_t len, memobj::Region* out) {
  if (!len || addr > UINT64_MAX - len) return false;
  const int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const bool found = memobj::region_from_maps_fd(fd, addr, out);
  close(fd);
  return found && out->lo <= addr && out->hi >= addr + len && out->shared;
}
bool same_shared_backing(const jit_pauth::Table::MaxRequest& r,
                         const memobj::Region& exec, const memobj::Region& write) {
  if (!exec.shared || !write.shared || !exec.inode || exec.inode != write.inode ||
      exec.dev != write.dev) return false;
  return exec.offset + (r.exec - exec.lo) == write.offset + (r.write - write.lo);
}
void record_maximum(uint64_t addr, uint64_t len, int tag, int requested,
                    int current, int old_max, unsigned reason, uint64_t pair_id) {
  const uint64_t seen = g_jit_max_events.fetch_add(1, std::memory_order_relaxed) + 1;
  if (seen > 16 && (seen & (seen - 1))) return;
  const uint64_t code = static_cast<unsigned>(tag) |
       (static_cast<uint64_t>(requested & 7) << 8) |
       (static_cast<uint64_t>(current & 7) << 12) |
       (static_cast<uint64_t>(old_max & 7) << 16) |
       (static_cast<uint64_t>(reason & 0xff) << 24);
  performance::mark(95, addr, len, code);
  performance::mark(95, pair_id, seen, 15 | (static_cast<uint64_t>(reason & 0xff) << 8));
}

// Only previously recorded shared MAP_JIT aliases are eligible. Never use
// write_code(), whose private-copy fallback would sever the JIT alias.
bool patch_jit_branch(uint64_t pc, uint32_t insn, bool sampled) {
  const uint32_t plain = jit_pauth::replacement(insn);
  if (!plain) return false;
  Hold hold(g_ranges_lock);
  const uint64_t dst = g_jit.alias(pc);
  if (!dst || !vm::range_in_guest(dst, 4) || !vm::range_in_guest(pc, 4)) {
    if (sampled) {
      ++g_jit_miss_samples;
      if ((g_jit_miss_samples & (g_jit_miss_samples - 1)) == 0) {
        performance::mark(95, pc, g_jit_miss_samples, 6 | (g_jit.state(pc) << 8));
      }
    }
    return false;
  }
  auto* rw = reinterpret_cast<uint32_t*>(dst);
  const auto* rx = reinterpret_cast<const uint32_t*>(pc);
  // A JIT or another trap handler may have changed the instruction.
  if (__atomic_load_n(rx, __ATOMIC_ACQUIRE) != insn ||
      !jit_pauth::replace_word(rw, insn, plain)) return false;
  __builtin___clear_cache(reinterpret_cast<char*>(dst), reinterpret_cast<char*>(dst + 4));
  __builtin___clear_cache(reinterpret_cast<char*>(pc), reinterpret_cast<char*>(pc + 4));
  // First patch and each power of two: bounded positive evidence without
  // emitting a record for every patched instruction.
  ++g_jit_patches;
  ipa_experiment::mark(1,3);
  if ((g_jit_patches & (g_jit_patches - 1)) == 0)
    performance::mark(94, g_jit_patches, insn, plain);
  return true;
}

bool jit_rewritten_meanwhile(uint64_t pc, uint32_t insn) {
  if (!jit_pauth::plain_branch(insn)) return false;
  Hold hold(g_ranges_lock);
  if (!g_jit_patches) return false;
  const uint64_t dst = g_jit.alias(pc);
  if (!dst || !vm::range_in_guest(dst, 4) ||
      __atomic_load_n(reinterpret_cast<const uint32_t*>(dst), __ATOMIC_ACQUIRE) != insn)
    return false;
  __builtin___clear_cache(reinterpret_cast<char*>(pc), reinterpret_cast<char*>(pc + 4));
  return true;
}

plain_forms::Lacks lacks() {
  return {g_address_pac, g_rcpc, g_cntpct.load(std::memory_order_relaxed)};
}

// The trap at pc: true when its page has been rewritten and the instruction is to run again.
bool rewrite_page(uint64_t pc) {
  performance::Wait metric(43, 3, 32);
  static uint32_t words[vm::kPage / 4];  // (under the lock)
  const auto l = lacks();
  if (!l.address_pac && !l.rcpc && !l.cntpct) return false;
  Hold hold(g_ranges_lock);
  if (!g_ranges.contains(pc)) return false;
  const uint64_t page = vm::round_down(pc), page_end = page + vm::kPage;
  // Runs of sections are written each for itself: what lies between them may not even be mapped.
  bool done = false;
  for (int i = 0; i < g_ranges.count; ++i) {
    const auto& r = g_ranges.ranges[i];
    const uint64_t lo = r.lo > page ? r.lo : page;
    const uint64_t hi = r.hi < page_end ? r.hi : page_end;
    if (lo >= hi) continue;
    const size_t count = (hi - lo) / 4;
    memcpy(words, reinterpret_cast<const void*>(lo), count * 4);
    bool changed = false;
    for (size_t k = 0; k < count; ++k)
      if (const uint32_t p = plain_forms::plain_form(words[k], l)) words[k] = p, changed = true;
    if (!changed) continue;
    if (!vm::write_code(lo, words, count * 4)) continue;
    if (pc >= lo && pc < hi) done = true;
  }
  return done;
}

// The trap at pc was taken before another thread rewrote its page: the word is plain by now.
bool rewritten_meanwhile(uint64_t pc) {
  const auto l = lacks();
  if (!l.address_pac && !l.rcpc && !l.cntpct) return false;
  Hold hold(g_ranges_lock);
  return g_ranges.contains(pc) && plain_forms::is_plain(*reinterpret_cast<const uint32_t*>(pc));
}

// The cache already contains unsigned addresses and ikernel disables guest
// address-authentication keys on hosts that implement them. The shared cache's
// authenticated branches, PAC/AUT, XPACD and most LDRAA are rewritten to plain forms when
// it is prepared, and XPACI and the stubs' BRAA where fwprep ran on a host without PAuth
// (tools/fwprep/cache.go: rewriteCode); what reaches here is the LDRAA whose offset no LDR
// takes, corecrypto, and code outside the cache (dyld, the programs).
bool address_pac(mcontext_t& m, uint32_t insn) {
  const uint32_t op = insn & 0xffffe000u;
  const uint32_t unary = insn & 0xffffffe0u;
  if (op == 0xdac10000u || (op == 0xdac12000u && ((insn >> 5) & 31) == 31) ||
      unary == 0xdac143e0u || unary == 0xdac147e0u) {
    m.pc += 4;  // PAC/AUT, their zero-modifier variants, and XPAC.
    return true;
  }

  const uint32_t branch = insn & 0xffdff800u;
  const bool reg_branch = branch == 0xd71f0800u ||
      (branch == 0xd61f0800u && (insn & 31) == 31);
  const bool ret = insn == 0xd65f0bffu || insn == 0xd65f0fffu;
  if (reg_branch || ret) {
    const unsigned reg = ret ? 30 : (insn >> 5) & 31;
    if (reg == 31) return false;
    const uint64_t target = m.regs[reg];
    if ((target & 3) || !vm::range_in_guest(target, 4)) return false;
    if (!ret && (insn & (1u << 21))) m.regs[30] = m.pc + 4;
    m.pc = target;
    return true;
  }

  if ((insn & 0xff200400u) != 0xf8200400u) return false;  // LDRAA/LDRAB.
  const unsigned rn = (insn >> 5) & 31;
  const unsigned rt = insn & 31;
  const bool write_back = insn & (1u << 11);
  if (write_back && rn == rt && rn != 31) return false;
  if (rn == 31 && (m.sp & 15)) return false;
  const int imm = static_cast<int>((insn >> 12) & 0x1ff) - static_cast<int>((insn >> 13) & 0x200);
  const uint64_t addr = (rn == 31 ? m.sp : m.regs[rn]) + imm * 8;
  uint64_t value;
  if (!vm::range_in_guest(addr, sizeof value)) return false;
  iovec local{&value, sizeof value};
  iovec remote{reinterpret_cast<void*>(addr), sizeof value};
  // A bad guest operand should fail without faulting in the host signal handler.
  const int saved_errno = errno;
  const auto bytes = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
  errno = saved_errno;
  if (bytes != sizeof value) return false;
  if (rt != 31) m.regs[rt] = value;
  if (write_back) {
    if (rn == 31) m.sp = addr;
    else m.regs[rn] = addr;
  }
  m.pc += 4;
  return true;
}

// LDAPR{B,H}: a load-acquire, done as LDAR's stronger one. The shared cache's are LDAR
// already where fwprep ran on a host without RCpc (tools/fwprep/cache.go); this is for the
// rest (corecrypto, dyld, the programs).
bool ldapr(mcontext_t& m, uint32_t insn) {
  const unsigned size = 1u << (insn >> 30);
  const unsigned rn = (insn >> 5) & 31;
  const unsigned rt = insn & 31;
  const uint64_t addr = rn == 31 ? m.sp : m.regs[rn];
  // What the hardware would fault on faults here too: unaligned, or not readable (looked at
  // without touching it, so as not to fault in the signal handler).
  if ((addr & (size - 1)) || !vm::range_in_guest(addr, size)) return false;
  uint64_t probe;
  iovec local{&probe, size};
  iovec remote{reinterpret_cast<void*>(addr), size};
  const int saved_errno = errno;
  const auto bytes = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
  errno = saved_errno;
  if (bytes != static_cast<ssize_t>(size)) return false;
  uint64_t value;
  switch (size) {
    case 1: value = __atomic_load_n(reinterpret_cast<uint8_t*>(addr), __ATOMIC_ACQUIRE); break;
    case 2: value = __atomic_load_n(reinterpret_cast<uint16_t*>(addr), __ATOMIC_ACQUIRE); break;
    case 4: value = __atomic_load_n(reinterpret_cast<uint32_t*>(addr), __ATOMIC_ACQUIRE); break;
    default: value = __atomic_load_n(reinterpret_cast<uint64_t*>(addr), __ATOMIC_ACQUIRE); break;
  }
  if (rt != 31) m.regs[rt] = value;
  m.pc += 4;
  return true;
}

// FEAT_SHA3 (EOR3, BCAX, RAX1, XAR): Apple Silicon arm64e binaries (such as macOS
// Installer Progress and SecurityAgent) emit these without a runtime capability check,
// trapping with SIGILL on ARMv8.2-A CPUs like Cortex-A76/A55.
bool sha3(mcontext_t& m, uint32_t insn) {
  auto* fp = fp_context(m);
  if (!fp) return false;
  const unsigned rd = insn & 31;
  const unsigned rn = (insn >> 5) & 31;
  const unsigned rm = (insn >> 16) & 31;
  if ((insn & 0xffe08000u) == 0xce000000u) {  // EOR3 Vd.16B, Vn.16B, Vm.16B, Va.16B
    const unsigned ra = (insn >> 10) & 31;
    fp->vregs[rd] = fp->vregs[rn] ^ fp->vregs[rm] ^ fp->vregs[ra];
  } else if ((insn & 0xffe08000u) == 0xce200000u) {  // BCAX Vd.16B, Vn.16B, Vm.16B, Va.16B
    const unsigned ra = (insn >> 10) & 31;
    fp->vregs[rd] = fp->vregs[rn] ^ (fp->vregs[rm] & ~fp->vregs[ra]);
  } else if ((insn & 0xffe0fc00u) == 0xce608c00u) {  // RAX1 Vd.2D, Vn.2D, Vm.2D
    uint64_t n[2], b[2], d[2];
    memcpy(n, &fp->vregs[rn], sizeof n);
    memcpy(b, &fp->vregs[rm], sizeof b);
    d[0] = n[0] ^ std::rotl(b[0], 1);
    d[1] = n[1] ^ std::rotl(b[1], 1);
    memcpy(&fp->vregs[rd], d, sizeof d);
  } else if ((insn & 0xffe00000u) == 0xce800000u) {  // XAR Vd.2D, Vn.2D, Vm.2D, #imm6
    const int imm6 = static_cast<int>((insn >> 10) & 63u);
    uint64_t n[2], b[2], d[2];
    memcpy(n, &fp->vregs[rn], sizeof n);
    memcpy(b, &fp->vregs[rm], sizeof b);
    d[0] = std::rotr(n[0] ^ b[0], imm6);
    d[1] = std::rotr(n[1] ^ b[1], imm6);
    memcpy(&fp->vregs[rd], d, sizeof d);
  } else {
    return false;
  }
  m.pc += 4;
  return true;
}

}  // namespace

bool emulates_address_pac() { return g_address_pac; }
bool emulates_generic_pac() { return g_generic_pac; }
const uint64_t* generic_key() { return g_generic_key.data(); }
void set_pacga_stubs(bool on) { g_pacga_stubs = on; }
void set_soft_pacga(bool on) { g_soft_pacga = on; }
bool pacga_stubs() { return (g_generic_pac || g_soft_pacga) && g_pacga_stubs; }

void init() {
  const unsigned long hwcap = getauxval(AT_HWCAP);
  g_jscvt = !(hwcap & HWCAP_JSCVT);
  g_address_pac = !(hwcap & HWCAP_PACA);
  const char* fast = getenv("IPA_FAST_CONVERT");
  g_fast_convert = g_jscvt && fast && strcmp(fast, "1") == 0;
  // Native conversion is independent of software conversion and JIT PAuth.
  const char* native = getenv("IPA_JSCVT_NATIVE");
  g_native_jscvt = g_jscvt && native && strcmp(native, "1") == 0;
  const char* jit = getenv("IPA_JIT_PAUTH");
  g_jit_requested = jit && strcmp(jit, "1") == 0;
  g_jit_enabled = g_address_pac && g_jit_requested;
  if (g_jit_requested && !g_address_pac) ipa_experiment::mark(1,8);
  if (!g_jscvt && fast && !strcmp(fast,"1")) ipa_experiment::mark(2,8);
  if (!g_jscvt && native && !strcmp(native,"1")) ipa_experiment::mark(3,8);
  g_generic_pac = !(hwcap & HWCAP_PACG);
  g_rcpc = !(hwcap & HWCAP_LRCPC);
  g_sha3 = !(hwcap & HWCAP_SHA3);
  // (also where the processor has PACGA: the shared cache may ask for it all the same, see emulate())
  if (getrandom(g_generic_key.data(), sizeof g_generic_key, 0) != sizeof g_generic_key)
    fatal("cannot initialize software PACGA key");
  if (g_jscvt || g_address_pac || g_generic_pac || g_rcpc || g_sha3)
    ILOG(kLoad, "software ARM64 instructions:%s%s%s%s%s", g_jscvt ? " JSCVT" : "",
         g_address_pac ? " address PAuth" : "", g_generic_pac ? " PACGA" : "",
         g_rcpc ? " RCpc" : "", g_sha3 ? " SHA3" : "");
}

// The host lets a guest read these counters only where its kernel enables them at EL0 (CNTKCTL_EL1),
// and Android leaves the physical counter off: a guest that times its frames reads CNTPCT_EL0 and
// takes SIGILL. Both counters count the same ticks at the same rate, so the physical one answers
// with the virtual one's reading, and CNTFRQ_EL0 with the host's rate.
static uint64_t host_counter() {
  uint64_t v;
  asm volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
  return v;
}

static uint64_t host_frequency() {
  uint64_t f;
  asm volatile("mrs %0, cntfrq_el0" : "=r"(f));
  return f;
}

bool jit_maximum_enabled() { return g_jit_enabled; }

bool jit_current_allowed(uint64_t addr, uint64_t len, int prot) {
  if (!g_jit_enabled) return true;
  Hold hold(g_ranges_lock);
  return g_jit.current_allowed(addr, len, prot);
}

bool jit_maximum_at(uint64_t addr, int* max, uint64_t* lo, uint64_t* hi) {
  if (!g_jit_enabled) return false;
  Hold hold(g_ranges_lock);
  return g_jit.maximum_at(addr, max, lo, hi);
}
bool jit_ceiling_overlaps(uint64_t addr, uint64_t len) {
  if (!g_jit_enabled) return false;
  Hold hold(g_ranges_lock);
  return g_jit.ceiling_overlaps(addr, len);
}

// On unrelated/disabled paths preserve pinned iDroid's existing no-op behavior.
// A matched pair with unverifiable old maximum, host mapping or concurrent
// mutation must fail rather than claim that maximum protection was enforced.
int jit_maximum_protect(uint64_t addr, uint64_t size, int requested_max) {
  if (!g_jit_enabled) return 0;
  if (!size || addr > UINT64_MAX - size ||
      addr + size > UINT64_MAX - (vm::kPage - 1)) return 4;
  const uint64_t begin = vm::round_down(addr);
  const uint64_t len = vm::round_up(addr + size) - begin;
  if (!len || !vm::range_in_guest(begin, len)) return 1;
  jit_pauth::Table::MaxRequest req{};
  int matched = 0;
  {
    Hold hold(g_ranges_lock);
    matched = g_jit.maximum_request(begin, len, requested_max, &req);
    if (!matched) g_jit.observe_unmatched_maximum(begin, len);
  }
  if (matched == 0) {
    record_maximum(begin, len, 14, requested_max, 0, 0, 0, 0);
    return 0;
  }
  if (matched < 0) {
    record_maximum(begin, len, 13, requested_max, 0, 0, 1, 0);
    return 2;
  }
  memobj::Region exec{}, write{};
  if (!read_jit_view(req.exec, req.len, &exec) ||
      !read_jit_view(req.write, req.len, &write) ||
      !same_shared_backing(req, exec, write) ||
      (req.side == 1 ? exec.prot : write.prot) != req.old_current ||
      (req.side == 1 ? write.prot : exec.prot) != req.other_current) {
    record_maximum(begin, len, 13, requested_max, req.old_current, req.old_max, 2, req.id);
    return 2;
  }
  const int current = req.old_current & requested_max;
  // Reserve a bounded ceiling first: if a concurrent remap invalidates the
  // pair AFTER host mprotect succeeds, the guest still cannot restore RWX.
  bool reserved = false;
  {
    Hold hold(g_ranges_lock);
    reserved = g_jit.reserve_maximum_ceiling(req);
  }
  if (!reserved) {
    record_maximum(begin, len, 13, requested_max, req.old_current, req.old_max, 5, req.id);
    return 2;
  }
  // Never grant permissions; keep the pair unavailable to the ISA handler
  // across the host call and its verification.
  JitProtectChange change(begin, len, current);
  if (mprotect(reinterpret_cast<void*>(begin), len, current) != 0) {
    {
      Hold hold(g_ranges_lock);
      g_jit.abort_maximum_ceiling(req);
    }
    record_maximum(begin, len, 13, requested_max, req.old_current, req.old_max, 3, req.id);
    ipa_experiment::mark(1,5|ipa_experiment::kJitProtection);
    return 2;
  }
  memobj::on_protect(begin, len, current);
  lazy::after_protect(begin, len, current);
  memobj::bump_maps_gen(begin, begin + len);
  // A changed backing, partial transition, or stale pair cannot be armed.
  memobj::Region after_exec{}, after_write{};
  const bool verified = read_jit_view(req.exec, req.len, &after_exec) &&
      read_jit_view(req.write, req.len, &after_write) &&
      same_shared_backing(req, after_exec, after_write) &&
      (req.side == 1 ? after_exec.prot : after_write.prot) == current &&
      (req.side == 1 ? after_write.prot : after_exec.prot) == req.other_current;
  bool committed = false;
  if (verified) {
    Hold hold(g_ranges_lock);
    committed = g_jit.commit_maximum(req);
  }
  change.succeeded = verified && committed;
  record_maximum(begin, len, change.succeeded ? 12 : 13, requested_max,
                 current, req.old_max, change.succeeded ? 0 : 4, req.id);
  return change.succeeded ? 0 : 2;
}

void note_jit(uint64_t addr, uint64_t len, int guest_prot) {
  if (!g_jit_enabled) return;
  Hold hold(g_ranges_lock);
  const bool added = g_jit.added(addr, len, guest_prot);
  performance::mark(95, addr, len, added ? 1 : 7);
}
uint64_t jit_origin(uint64_t src, uint64_t len) {
  if (!g_jit_enabled) return 0;
  Hold hold(g_ranges_lock);
  return g_jit.origin(src, len);
}
void note_jit_alias(uint64_t token, uint64_t src, uint64_t dst, uint64_t len,
                    int src_prot, int dst_prot) {
  if (!g_jit_enabled || !token) return;
  Hold hold(g_ranges_lock);
  const bool added = g_jit.shared_alias(token, src, dst, len, src_prot, dst_prot);
  performance::mark(95, src, len, (added ? 2 : 8) | (src_prot << 8) | (dst_prot << 12));
  if (added && g_jit.alias(src)) performance::mark(94, 0, 1, len);
}
void jit_unmap(uint64_t addr, uint64_t len) {
  if (!g_jit_enabled) return;
  Hold hold(g_ranges_lock);
  g_jit.forget(addr, len);
}
void jit_mapping_replaced(uint64_t addr, uint64_t len) {
  if (!g_jit_enabled) return;
  Hold hold(g_ranges_lock);
  g_jit.mapped_replacement_succeeded(addr, len);
}
uint64_t jit_protect_begin(uint64_t addr, uint64_t len) {
  if (!g_jit_enabled) return 0;
  Hold hold(g_ranges_lock);
  return g_jit.begin_protect(addr, len);
}
void jit_protect_end(uint64_t ticket, int prot, bool success) {
  if (!g_jit_enabled || !ticket) return;
  Hold hold(g_ranges_lock);
  const unsigned activated = g_jit.end_protect(ticket, prot, success);
  if (activated) performance::mark(95, activated, prot, 3);
}

void note_image(uint64_t header, uint64_t len) {
  Hold hold(g_ranges_lock);
  g_ranges.forget(header, header + len);
  plain_forms::each_code_section(header, len, [](uint64_t lo, uint64_t hi) { g_ranges.add(lo, hi); });
}

void note_copy(uint64_t src, uint64_t dst, uint64_t len) {
  Hold hold(g_ranges_lock);
  g_ranges.copy(src, dst, len);
}

void forget(uint64_t addr, uint64_t len) {
  Hold hold(g_ranges_lock);
  g_ranges.forget(addr, addr + len);
}

void reset_after_fork() { new (&g_ranges_lock) Lock(); g_jit = {}; g_jit_patches = 0; g_jit_miss_samples = 0; g_jit_reported = false; g_jit_max_events.store(0, std::memory_order_relaxed); loader::reset_code_lock(); }  // (the lock may be another thread's, not here)

void forget_all() {
  reset_after_fork();
  loader::forget_image_stubs();
  g_ranges.count = 0;
}

bool emulate(ucontext_t* uc) {
  auto& m = uc->uc_mcontext;
  uint32_t insn;
  memcpy(&insn, reinterpret_cast<void*>(m.pc), sizeof insn);
  if (insn == 0) {
    uint64_t site = 0;
    uint32_t original = 0;
    if (loader::jscvt_stub_fault(m.pc, &site, &original)) {
      // This UDF belongs to a published and validated native trampoline.
      // The trampoline restored all guest registers, flags and stack before
      // trapping. Re-execute only the original emulation at the original PC.
      m.pc = site;
      return jscvt(m, original);
    }
  }
  performance::IsaSample isa_sample(m.pc, insn);
  if (isa_sample.started) {
    Hold hold(g_ranges_lock);
    if (!g_jit_reported) {
      g_jit_reported = true;
      performance::mark(95, g_jit_requested, g_jit_enabled, 4);
    }
  }
  // A complete FJCVTZS decode cannot be a PACGA stub branch, counter
  // access or old-CPU replacement. Keep the original exception semantics.
  if (g_fast_convert && (insn & 0xfffffc00u) == 0x1e7e0000u) {
    ipa_experiment::mark(2,1);
    if (isa_sample.started) performance::mark(98, m.pc, insn, 1);
    const uint64_t site = m.pc;
    const bool converted = jscvt(m, insn);
    if (converted && g_fast_convert) ipa_experiment::mark(2,2);
    if (converted && g_native_jscvt) loader::patch_jscvt(site, insn);
    return converted;
  }
  // Before the feature flags: a host that has all of JSCVT, PAuth and RCpc still traps these.
  const uint32_t op = insn & 0xffffffe0u;
  if (op == 0xd53be020u) {  // mrs xN, CNTPCT_EL0
    g_cntpct.store(true, std::memory_order_relaxed);
    if (rewrite_page(m.pc)) return true;
  }
  if (op == 0xd53be000u ||  // mrs xN, CNTFRQ_EL0
      op == 0xd53be020u ||  // mrs xN, CNTPCT_EL0
      op == 0xd53be040u) {  // mrs xN, CNTVCT_EL0
    const unsigned rt = insn & 31;
    if (rt != 31) m.regs[rt] = op == 0xd53be000u ? host_frequency() : host_counter();
    m.pc += 4;
    return true;
  }
  // PACGA where fwprep found the host's cores to disagree on it: UDF #(1<<15 | m<<10 | n<<5 | d), in
  // the shared cache alone (tools/fwprep/cache.go: Options.SoftPacga).
  if (pacga::is_soft_pacga(insn) && m.pc >= vm::kSharedRegionBase && m.pc < vm::kAllocHint) {
    const uint64_t site = m.pc;
    generic_pac(m, (insn >> 10) & 31, (insn >> 5) & 31, insn & 31);
    if (pacga_stubs()) loader::patch_pacga(site, insn);
    return true;
  }
  // Another thread may have rewritten a shared-cache PACGA or SoftPacga UDF to its stub after this thread trapped.
  if (pacga_stubs() && loader::is_pacga_branch(m.pc, insn)) return true;
  if (old_cpu::needed()) {
    Hold hold(g_ranges_lock);
    if (old_cpu::emulate(m, insn, g_ranges.contains(m.pc))) return true;
  }
  if (!g_jscvt && !g_address_pac && !g_generic_pac && !g_rcpc && !g_sha3) return false;
  if (plain_forms::plain_form(insn, lacks()) && rewrite_page(m.pc)) return true;
  if (g_jscvt && (insn & 0xfffffc00u) == 0x1e7e0000u) {
    const uint64_t site = m.pc;
    const bool converted = jscvt(m, insn);
    if (converted && g_fast_convert) ipa_experiment::mark(2,3);
    if (converted && g_native_jscvt) loader::patch_jscvt(site, insn);
    return converted;
  }
  if (g_sha3 && (insn & 0xff000000u) == 0xce000000u)
    return sha3(m, insn);
  if (g_generic_pac && pacga::is_pacga(insn)) {
    const unsigned rd = insn & 31;
    const unsigned rn = (insn >> 5) & 31;
    const unsigned rm = (insn >> 16) & 31;
    if (rd != 31) m.regs[rd] = generic_code(rn == 31 ? 0 : m.regs[rn], rm == 31 ? m.sp : m.regs[rm]);
    // This one is done; the next run at this site takes a stub instead, where it can.
    if (pacga_stubs()) loader::patch_pacga(m.pc, insn);
    m.pc += 4;
    return true;
  }
  if (g_rcpc && (insn & 0x3ffffc00u) == 0x38bfc000u)
    return ldapr(m, insn);
  if (g_address_pac) {
    const uint64_t pc = m.pc;
    if (address_pac(m, insn)) {
      if (g_jit_enabled) {
        patch_jit_branch(pc, insn, isa_sample.started != 0);
      }
      return true;
    }
    if (g_jit_enabled && jit_rewritten_meanwhile(pc, insn)) return true;
  }
  return rewritten_meanwhile(m.pc);
}

}  // namespace idroid::isa_compat
