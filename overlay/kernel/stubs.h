// SPDX-License-Identifier: GPL-3.0-or-later

// Instructions of iOS that this processor lacks, done by stubs (docs/lse.md): the atomic ones
// (kernel/lse.h) and half-precision arithmetic (kernel/fp16.h). Each traps. The first trap at a site
// writes a stub and rewrites the site to a B into it, or to the one plain instruction that does the
// same: later runs take no signal. A site that must keep its bytes goes on trapping, and is sent to its
// stub each time.
//
// Nothing here depends on the rest of the kernel (memory is reached through Hooks), so that the tests in
// tests/host run the same code on a device.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "fp16.h"
#include "lse.h"

namespace idroid::stubs {

constexpr size_t kStubBytes = lse::kStubBytes > fp16::kStubBytes ? lse::kStubBytes : fp16::kStubBytes;

// The stub at `at` for `insn` at `site`: its size, or 0 where insn is none of theirs.
size_t emit(uint32_t* out, uint64_t at, uint64_t site, uint32_t insn);
// Whether there is a stub for insn.
bool known(uint32_t insn);

struct Hooks {
  // Writes n bytes of code at addr, which is executable and stays so. cache: addr is in the shared
  // cache or a region beside it.
  bool (*write)(uint64_t addr, const void* bytes, size_t n, bool cache);
  // Maps `bytes` of executable memory within a branch's reach of site; 0 where there is none.
  uint64_t (*near)(uint64_t site, size_t bytes);
};

// The stubs of one process. The caller holds its lock for all but is_ours.
class Sites {
 public:
  static constexpr int kMaxRegions = 128;
  static constexpr int kMaxKept = 1024;                // a power of two
  static constexpr size_t kNearBytes = 0x10000;        // 64 KiB: some 700 stubs

  explicit constexpr Sites(Hooks hooks) : hooks_(hooks) {}

  // Forgets everything: the address space is a new one.
  void reset();
  // Forgets what is not of the shared cache: exec, where the cache stays mapped.
  void reset_images();
  // Memory for stubs beside the shared cache's code.
  bool add_cache_region(uint64_t lo, uint64_t hi) { return add(lo, hi, true); }
  int regions() const { return count_.load(std::memory_order_relaxed); }

  // Where the thread that trapped on `insn` at `site` goes on: in a stub, or at the site again where
  // another thread rewrote it meanwhile. rewrite: the site may be made a branch. 0: no room.
  uint64_t enter(uint64_t site, uint32_t insn, bool rewrite, bool cache);
  // Whether insn, read at site after a trap, is what enter() put there.
  bool is_ours(uint64_t site, uint32_t insn) const;

  uint64_t rewritten() const { return rewritten_; }
  int kept() const { return nkept_; }

 private:
  struct Region {
    uint64_t lo, hi;
    std::atomic<uint64_t> used;
    bool cache;
  };
  struct Kept {
    uint64_t site, stub;
    uint32_t insn;
  };

  bool add(uint64_t lo, uint64_t hi, bool cache);
  uint64_t place(uint64_t site, uint32_t insn, bool cache);
  Kept& slot(uint64_t site);

  Hooks hooks_;
  Region regions_[kMaxRegions] = {};
  std::atomic<int> count_{0};
  Kept kept_[kMaxKept] = {};
  int nkept_ = 0;
  uint64_t rewritten_ = 0;
};

}  // namespace idroid::stubs
