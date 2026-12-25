// SPDX-License-Identifier: GPL-3.0-or-later

// Armv8.1's atomic instructions (FEAT_LSE: LD<op>, SWP, CAS, CASP) on a processor without them
// (docs/lse.md): stubs that do the same with a load-exclusive/store-exclusive loop. Where they go is
// kernel/stubs.h's.
#pragma once

#include <cstddef>
#include <cstdint>

namespace idroid::lse {

// LD<op>/ST<op> (ADD, CLR, EOR, SET, SMAX, SMIN, UMAX, UMIN) of 1, 2, 4 or 8 bytes.
inline bool is_ld_op(uint32_t w) { return (w & 0x3f208c00u) == 0x38200000u; }
inline bool is_swp(uint32_t w) { return (w & 0x3f20fc00u) == 0x38208000u; }
inline bool is_cas(uint32_t w) { return (w & 0x3fa07c00u) == 0x08a07c00u; }
// CASP: Xs and Xt are the first of a pair, so even.
inline bool is_casp(uint32_t w) { return (w & 0xbfa17c01u) == 0x08207c00u; }
inline bool is_lse(uint32_t w) { return is_ld_op(w) || is_swp(w) || is_cas(w) || is_casp(w); }

// The stub at `at` for the instruction `insn` at `site`: does what it does and branches to site + 4.
// Registers it needs are saved below the stack pointer and the 128-byte red zone. It changes no
// register but the instruction's own results, no flag, and no memory above the red zone. Returns its
// size in bytes (at most kStubBytes), or 0 where insn is none of the above or site is out of reach.
constexpr size_t kStubBytes = 96;
size_t emit_stub(uint32_t* out, uint64_t at, uint64_t site, uint32_t insn);

}  // namespace idroid::lse
