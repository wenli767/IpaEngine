// SPDX-License-Identifier: GPL-3.0-or-later
#include "jit_pauth.h"
#include <cassert>
#include <cstdlib>
#include <unistd.h>
#include <thread>

using namespace idroid::jit_pauth;
int main() {
  assert(replacement(0xd65f0fff) == 0xd65f03c0);
  assert(replacement(0xd65f0bff) == 0xd65f03c0);
  assert(replacement(0xd73f0e1e) == 0xd63f0200);
  assert(replacement(0xd73f0cbe) == 0xd63f00a0);
  assert(replacement(0xd71f0e11) == 0xd61f0200);
  assert(!replacement(0xd73f0fff));
  assert(!replacement(0x1e7e0000));
  assert(!replacement(0x9ac03000));
  assert(!replacement(0xf8200400));
  assert(!replacement(0xdac10000));
  assert(!replacement(0xd65f03c0));
  assert(plain_branch(0xd63f0200));
  constexpr int rx = PROT_READ | PROT_EXEC, rw = PROT_READ | PROT_WRITE, rwx = rx | rw;
  Table t;
  constexpr uint64_t a = 0x10000, b = 0x40000, n = 0x4000;
  assert(!t.shared_alias(1,a,b,n,rx,rw));
  // WebKit reserves a pool, replaces both guard pages, then aliases the
  // interior while both mappings still have RWX. v0.3.11 rejected both steps.
  assert(t.added(a-n, 4*n, rwx));
  const auto original = t.origin(a,2*n);
  assert(original);
  t.forget(a-n,n); t.forget(a+2*n,n);
  const auto token = t.origin(a,2*n);
  assert(token && token != original);
  assert(!t.origin(a-n,n) && !t.origin(a+2*n,n));
  assert(!t.shared_alias(original,a,b,2*n,rwx,rwx));
  assert(!t.shared_alias(token,a,a+n,2*n,rwx,rwx));
  assert(!t.shared_alias(token,a,b,3*n,rwx,rwx));
  assert(t.shared_alias(token,a,b,2*n,rwx,rwx));
  assert(t.state(a)==2 && !t.alias(a));
  Table::MaxRequest ereq{}, wreq{};
  assert(t.maximum_request(a,2*n,rx,&ereq)==1);
  assert(ereq.old_max==rwx && ereq.old_current==rwx);
  assert(t.reserve_maximum_ceiling(ereq));
  assert(!t.current_allowed(a,2*n,rwx)); // pending max blocks escalation
  auto abort_ticket=t.begin_protect(a,2*n);
  t.abort_maximum_ceiling(ereq); // failed host mprotect restores old limit
  assert(t.current_allowed(a,2*n,rwx));
  t.end_protect(abort_ticket,rwx,false); // failed operation invalidates the pair
  t.forget(a,2*n);
  assert(t.added(a,2*n,rwx));
  assert(t.shared_alias(t.origin(a,2*n),a,b,2*n,rwx,rwx));
  assert(t.maximum_request(a,2*n,rx,&ereq)==1);
  assert(t.maximum_request(b,2*n,rw,&wreq)==1);
  assert(t.reserve_maximum_ceiling(ereq));
  assert(t.reserve_maximum_ceiling(wreq));
  assert(t.maximum_request(a+n,n,rx,nullptr)==-1);
  assert(t.maximum_request(a,2*n,rw,nullptr)==-1);
  auto ticket = t.begin_protect(a,2*n);
  assert(!t.origin(a,n) && !t.alias(a));
  assert(t.commit_maximum(ereq));
  assert(t.end_protect(ticket,rx,true)==0 && !t.alias(a));
  int max=0;
  assert(t.maximum_at(a,&max) && max==rx);
  assert(!t.current_allowed(a,2*n,rwx));
  assert(t.current_allowed(a,2*n,rx));
  ticket = t.begin_protect(b,2*n);
  assert(!t.alias(a));
  assert(t.commit_maximum(wreq));
  assert(t.end_protect(ticket,rw,true)==1);
  assert(t.maximum_at(b,&max) && max==rw);
  assert(!t.current_allowed(b,2*n,rwx));
  assert(t.alias(a+4)==b+4 && t.alias(a+2*n-4)==b+2*n-4);
  assert(!t.alias(a+1) && !t.alias(a+2*n) && !t.alias(b));
  ticket = t.begin_protect(b+n,n); // partial change fails closed
  assert(!t.alias(a)); t.end_protect(ticket,PROT_READ,true);
  auto current = t.origin(a,2*n);
  assert(t.shared_alias(current,a,b,2*n,rx,rw));
  ticket=t.begin_protect(b,2*n); // failed change cannot re-arm
  assert(!t.alias(a)); t.end_protect(ticket,rw,false);
  assert(!t.alias(a));
  assert(t.shared_alias(current,a,b,2*n,rx,rw));
  auto second_ticket=t.begin_protect(b,2*n);
  auto third=t.begin_protect(b,2*n); // concurrent changes invalidate
  t.end_protect(third,rw,true); t.end_protect(second_ticket,rw,true);
  assert(!t.alias(a));
  assert(t.shared_alias(current,a,b,2*n,rx,rw));
  ticket=t.begin_protect(b,2*n); t.forget(b,2*n);
  t.end_protect(ticket,rw,true);
  assert(!t.alias(a));
  t.forget(a+n,n); // tentative unmap invalidates pair, not its ceiling
  assert(t.origin(a,n) && !t.origin(a,2*n));
  assert(t.maximum_at(a,&max) && max==rx);
  assert(t.maximum_at(a+n,&max) && max==rx);
  assert(!t.current_allowed(a+n,n,rwx)); // failed host unmap must not grant rights
  t.mapped_replacement_succeeded(a+n,n);
  assert(!t.maximum_at(a+n,&max));
  assert(!t.current_allowed(a,n,rwx));
  assert(t.current_allowed(a+n,n,rwx)); // confirmed replacement resets reused range
  assert(!t.shared_alias(current,a,b,n,rx,rw));
  Table split;
  assert(split.added(a,3*n)); split.forget(a+n,n);
  assert(split.origin(a,n) && split.origin(a+2*n,n) && !split.origin(a,3*n));
  Table unknown;
  assert(unknown.added(a,2*n)); // no verified guest RWX mapping
  assert(unknown.shared_alias(unknown.origin(a,2*n),a,b,2*n,rwx,rwx));
  assert(unknown.maximum_request(a,2*n,rx,nullptr)==-1);
  Table invalidated_after_success;
  assert(invalidated_after_success.added(a,2*n,rwx));
  assert(invalidated_after_success.shared_alias(
      invalidated_after_success.origin(a,2*n),a,b,2*n,rwx,rwx));
  Table::MaxRequest unrearmed{};
  assert(invalidated_after_success.maximum_request(a,2*n,rx,&unrearmed)==1);
  assert(invalidated_after_success.reserve_maximum_ceiling(unrearmed));
  auto in_flight=invalidated_after_success.begin_protect(a,2*n);
  invalidated_after_success.forget(a,2*n); // concurrent remap invalidates pair
  assert(!invalidated_after_success.commit_maximum(unrearmed));
  invalidated_after_success.end_protect(in_flight,rx,true);
  assert(!invalidated_after_success.current_allowed(a,2*n,rwx));

  Table races;
  assert(races.added(a,2*n,rwx));
  assert(races.shared_alias(races.origin(a,2*n),a,b,2*n,rwx,rwx));
  Table::MaxRequest race_req{};
  assert(races.maximum_request(a,2*n,rx,&race_req)==1);
  auto stale=races.begin_protect(a,2*n);
  auto competing=races.begin_protect(a,2*n); // invalidates the pair
  assert(!races.commit_maximum(race_req));
  races.end_protect(stale,rx,true); races.end_protect(competing,rx,true);
  assert(!races.alias(a));
  char path[]="/tmp/ipa-jit-test-XXXXXX";
  int fd=mkstemp(path);
  assert(fd>=0); unlink(path);
  assert(ftruncate(fd,4096)==0);
  auto* w=static_cast<uint32_t*>(mmap(nullptr,4096,rw,MAP_SHARED,fd,0));
  auto* x=static_cast<uint32_t*>(mmap(nullptr,4096,rw,MAP_SHARED,fd,0));
  assert(w!=MAP_FAILED && x!=MAP_FAILED);
  close(fd);
  Table real;
  auto exec_addr=reinterpret_cast<uint64_t>(x), write_addr=reinterpret_cast<uint64_t>(w);
  assert(real.added(exec_addr,4096,rwx));
  assert(real.shared_alias(real.origin(exec_addr,4096),exec_addr,write_addr,4096,rwx,rwx));
  assert(!real.alias(exec_addr));
  Table::MaxRequest xr{}, wr{};
  assert(real.maximum_request(exec_addr,4096,rx,&xr)==1);
  auto xt=real.begin_protect(exec_addr,4096);
  assert(mprotect(x,4096,rx)==0);
  assert(real.commit_maximum(xr));
  real.end_protect(xt,rx,true);
  assert(!real.alias(exec_addr));
  assert(real.maximum_request(write_addr,4096,rw,&wr)==1);
  auto wt=real.begin_protect(write_addr,4096);
  assert(mprotect(w,4096,rw)==0);
  assert(real.commit_maximum(wr));
  real.end_protect(wt,rw,true);
  assert(real.alias(exec_addr)==write_addr);
  *w=0xd65f0fff;
  assert(*x==*w);
  assert(!replace_word(w,0xd65f0bff,0xd65f03c0));
  bool first=false, second=false;
  std::thread one([&]{first=replace_word(w,0xd65f0fff,0xd65f03c0);});
  std::thread two([&]{second=replace_word(w,0xd65f0fff,0xd65f03c0);});
  one.join(); two.join();
  assert(first!=second && *x==0xd65f03c0);
  assert(munmap(w,4096)==0 && munmap(x,4096)==0);
}
