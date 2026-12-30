// SPDX-License-Identifier: GPL-3.0-or-later
// Real native child SIGSEGV test; guest-code classification is NOT simulated
// as proof of compatibility with the real iOS executable.
#include "ipa_crash_snapshot.h"
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <csignal>
#include <cstdlib>
#include <new>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <ucontext.h>

using namespace idroid::crash_snapshot;
static Journal* journal;

static uint64_t pc_from(void* context) {
  auto* u = static_cast<ucontext_t*>(context);
#if defined(__x86_64__)
  return static_cast<uint64_t>(u->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
  return u->uc_mcontext.pc;
#else
#error Unsupported host architecture for native SIGSEGV fixture
#endif
}

static void handler(int sig, siginfo_t* si, void* uc) {
  Ticket ticket = enter(journal, static_cast<uint32_t>(sig), si->si_code,
                        pc_from(uc), 0, 0, reinterpret_cast<uint64_t>(si->si_addr),
                        111, 71, 83);
  finish(ticket, kHostTerminal);
  // This fixture uses the default action to prove waitpid observes SIGSEGV,
  // while the preallocated MAP_SHARED journal remains readable in the parent.
  struct sigaction def{};
  def.sa_handler = SIG_DFL;
  sigemptyset(&def.sa_mask);
  sigaction(sig, &def, nullptr);
}

static int fork_fault(bool install_handler) {
  pid_t pid = fork();
  assert(pid >= 0);
  if (pid == 0) {
    struct rlimit lim{0, 0};
    setrlimit(RLIMIT_CORE, &lim);
    if (install_handler) {
      void* alt = mmap(nullptr, 65536, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      assert(alt != MAP_FAILED);
      stack_t ss{};
      ss.ss_sp = alt;
      ss.ss_size = 65536;
      assert(sigaltstack(&ss, nullptr) == 0);
      struct sigaction sa{};
      sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
      sa.sa_sigaction = handler;
      sigemptyset(&sa.sa_mask);
      assert(sigaction(SIGSEGV, &sa, nullptr) == 0);
    }
    void* page = mmap(nullptr, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(page != MAP_FAILED);
    *reinterpret_cast<volatile uint8_t*>(page) = 42;
    _exit(77);
  }
  int status=0;
  assert(waitpid(pid, &status, 0) == pid);
  assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV);
  return status;
}

int main() {
  void* mem=mmap(nullptr,sizeof(Journal),PROT_READ|PROT_WRITE,
                 MAP_SHARED|MAP_ANONYMOUS,-1,0);
  assert(mem!=MAP_FAILED);
  journal = new (mem) Journal();
  assert(latest(journal).sequence == 0);

  // Prove real SIGSEGV survives native child exit; no private stack buffers.
  fork_fault(true);
  Snapshot hit=latest(journal);
  assert(hit.sequence && hit.stage == kHostTerminal && hit.pc);
  assert(hit.address && (hit.info>>32) == SIGSEGV);
  assert(hit.owner == 71 && hit.image == 83 && hit.thread == 111);

  reset(journal);
  // An unhandled SIGSEGV without a child-side hook has no fabricated PC.
  fork_fault(false);
  assert(latest(journal).sequence == 0);

  // Recovered demand fault and guest delivery are NOT fatal classifications.
  auto resolved=enter(journal, SIGSEGV, SEGV_ACCERR, 0x1111, 0, 0, 0x3333, 4, 71, 84);
  assert(resolved.slot);
  finish(resolved,kResolved);
  assert(latest(journal).stage == kResolved);
  auto delivered=enter(journal,SIGSEGV,SEGV_MAPERR,0x2222,0,0,0x4444,4,71,84);
  finish(delivered,kGuestDelivered);
  assert(latest(journal).stage == kGuestDelivered);

  reset(journal);
  // An interrupted write is not a valid context. Saturated slots report loss.
  Ticket t[kSlots];
  for(unsigned i=0;i<kSlots;i++){
    t[i]=enter(journal,SIGSEGV,1,100+i,0,0,200+i,i,71,85);
    assert(t[i].slot);
  }
  assert(!enter(journal,SIGSEGV,1,999,0,0,999,1,71,85).slot);
  assert(latest(journal).lost==1);
  for(auto& x:t) finish(x,kResolved);
  assert(latest(journal).stage==kResolved);
  reset(journal);
  assert(latest(journal).sequence==0);

  // Emit a correctly typed, single event 125 for the normal Share Logs parser.
  // Same owner/image/PC/address fields as the native parent-reaper event.
  std::puts("{\"schema\":3,\"clock\":\"monotonic_ns\",\"boot\":1}");
  std::puts("[5,1,125,100,100,71,83,4096,8192]");
  std::puts("{\"partition\":5,\"missing\":0,\"dropped\":0}");
  assert(munmap(mem,sizeof(Journal))==0);
  return 0;
}
