// SPDX-License-Identifier: GPL-3.0-or-later

// ikernel's part in the tests of kernel/stubs.h, played by a handler of SIGILL.
#pragma once

#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>

#include <atomic>
#include <cstdint>
#include <cstring>

#include "../../kernel/stubs.h"

using namespace idroid;

static bool write_code(uint64_t addr, const void* bytes, size_t n, bool) {
  const uint64_t lo = addr & ~4095ull, hi = (addr + n + 4095) & ~4095ull;
  if (mprotect(reinterpret_cast<void*>(lo), hi - lo, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return false;
  memcpy(reinterpret_cast<void*>(addr), bytes, n);
  __builtin___clear_cache(reinterpret_cast<char*>(addr), reinterpret_cast<char*>(addr + n));
  return mprotect(reinterpret_cast<void*>(lo), hi - lo, PROT_READ | PROT_EXEC) == 0;
}
static uint64_t near_memory(uint64_t site, size_t bytes) {
  for (uint64_t off = 0x100000; off < 0x7000000; off += 0x100000) {
    void* want = reinterpret_cast<void*>((site & ~0xffffull) + off);
    void* p = mmap(want, bytes, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == want) return reinterpret_cast<uint64_t>(p);
    if (p != MAP_FAILED) munmap(p, bytes);
  }
  return 0;
}
static stubs::Sites g_sites({write_code, near_memory});
static std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
static std::atomic<uint64_t> g_traps{0};
static std::atomic<bool> g_rewrite{true};

static void on_ill(int, siginfo_t*, void* context) {
  auto& m = static_cast<ucontext_t*>(context)->uc_mcontext;
  g_traps.fetch_add(1, std::memory_order_relaxed);
  while (g_lock.test_and_set(std::memory_order_acquire)) {}
  const uint32_t insn = *reinterpret_cast<const uint32_t*>(m.pc);
  uint64_t to = stubs::known(insn) ? g_sites.enter(m.pc, insn, g_rewrite, false) : 0;
  if (!to && g_sites.is_ours(m.pc, insn)) to = m.pc;
  g_lock.clear(std::memory_order_release);
  if (!to) {
    signal(SIGILL, SIG_DFL);
    return;
  }
  m.pc = to;
}
static void catch_traps() {
  struct sigaction sa{};
  sa.sa_sigaction = on_ill;
  sa.sa_flags = SA_SIGINFO | SA_NODEFER;
  sigaction(SIGILL, &sa, nullptr);
}
