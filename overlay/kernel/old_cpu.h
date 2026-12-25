// SPDX-License-Identifier: GPL-3.0-or-later

// iOS on processors without LSE, FP16, RDM or DotProd (docs/lse.md): what iDroid's loader.cpp and
// isa_compat.cpp call. The stubs themselves are in kernel/stubs.h.
#pragma once

#include <sched.h>
#include <ucontext.h>

#include <cstdint>

#include "stubs.h"

namespace idroid::old_cpu {

// Whether this processor lacks one of them.
bool needed();
// Those it lacks, for the log: " LSE FP16".
const char* lacks();
// After a trap on `insn` at m.pc: true when the thread can go on, in the stub or at the site another
// thread rewrote meanwhile. in_image: the site is in an image's sections of instructions.
bool emulate(mcontext_t& m, uint32_t insn, bool in_image);

}  // namespace idroid::old_cpu

// In old_cpu_loader.inc.
namespace idroid::loader {

// Where the thread goes on that trapped on `insn` at `site`, or 0 where there is no room for a stub. The
// site becomes a branch into the stub where it is the shared cache's code, or an image's (in_image).
uint64_t enter_stub(uint64_t site, uint32_t insn, bool in_image);
// True when `insn` at `site` is what enter_stub made of it.
bool is_stubbed(uint64_t site, uint32_t insn);
// In a fork's child: the lock of rewriting code may be held by a thread that is not here.
void reset_code_lock();
// The images are gone (exec); the shared cache may stay.
void forget_image_stubs();

}  // namespace idroid::loader
