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
  constexpr int rx = PROT_READ | PROT_EXEC, rw = PROT_READ | PROT_WRITE;
  Table t;
  constexpr uint64_t a = 0x10000, b = 0x20000, n = 0x4000;
  assert(!t.shared_alias(1,a,b,n,rx,rw));
  t.added(a,n);
  auto token = t.origin(a,n);
  assert(token);
  assert(!t.shared_alias(token,a,b,n,rw,rx));
  assert(!t.shared_alias(token,a,b,n,rx,rw|PROT_EXEC));
  assert(!t.shared_alias(token,a,a+4,n,rx,rw));
  assert(!t.shared_alias(token,a,b,n+4,rx,rw));
  t.protect(a,n,rx);
  assert(!t.shared_alias(token,a,b,n,rx,rw));
  token=t.origin(a,n);
  assert(t.shared_alias(token,a,b,n,rx,rw));
  assert(t.alias(a+4)==b+4);
  assert(t.alias(a+n-4)==b+n-4);
  assert(!t.alias(a+1) && !t.alias(a+n) && !t.alias(b));
  t.protect(b+4096,4096,PROT_READ);
  assert(!t.alias(a));
  assert(t.shared_alias(token,a,b,n,rx,rw));
  t.forget(b+4096,4096);
  assert(!t.alias(a));
  t.forget(a,n);
  t.added(a,n);
  assert(!t.shared_alias(token,a,b,n,rx,rw));
  char path[]="/tmp/ipa-jit-test-XXXXXX";
  int fd=mkstemp(path);
  assert(fd>=0); unlink(path);
  assert(ftruncate(fd,4096)==0);
  auto* w=static_cast<uint32_t*>(mmap(nullptr,4096,rw,MAP_SHARED,fd,0));
  auto* x=static_cast<uint32_t*>(mmap(nullptr,4096,rx,MAP_SHARED,fd,0));
  assert(w!=MAP_FAILED && x!=MAP_FAILED);
  close(fd);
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
