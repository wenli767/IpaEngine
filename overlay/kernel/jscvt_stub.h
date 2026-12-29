// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace idroid::jscvt_stub {

// Assembly saves x0..x30 before the software call. The source Dn is moved
// into a saved 64-bit bit pattern before entering C++ and Qn is not modified.
// Values at the frame have the original guest register semantics, not the
// host ABI's scratch register semantics.
struct Frame {
  uint64_t x[31];
  uint64_t nzcv, fpsr, fpcr, source_bits;
};
static_assert(sizeof(Frame) == 280, "jscvt assembly frame ABI");

// Compiled with -mgeneral-regs-only and -ffixed-x18; no FP/SIMD calls.
// Returns 1 if the normal conversion was completed, 0 if the original
// SIGILL emulator must handle FPCR alternate/trapping modes.
extern "C" int idroid_jscvt_apply(Frame* state, uint32_t insn);

// A complete, PC-relocation-safe, site-specific thunk, including its UDF
// fallback marker. Returns zero if the branch distance or template is wrong.
// Copies only into out; loader publishes this before replacing the site word.
size_t emit(uint8_t* out, size_t cap, uint64_t at, uint64_t site, uint32_t insn);

// Only a fault within a published stub may be redirected to the
// original FJCVTZS, with its original PC and architectural state intact.
bool fallback(uint64_t pc, uint64_t region_lo, uint64_t region_used,
              uint64_t* original_pc, uint32_t* original_insn);

// Validate a branch and its metadata against the original site and opcode.
bool published(uint64_t site,uint32_t original,uint32_t branch,uint64_t region_lo,uint64_t region_used);

} // namespace idroid::jscvt_stub

namespace idroid::loader {
enum class JscvtPatch { NotEligible, Published, Contended, Failed };
JscvtPatch patch_jscvt(uint64_t site, uint32_t insn);
bool jscvt_stub_fault(uint64_t pc, uint64_t* original_pc, uint32_t* original_insn);
}
