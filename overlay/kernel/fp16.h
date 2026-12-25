// SPDX-License-Identifier: GPL-3.0-or-later

// Armv8.2's half-precision arithmetic (FEAT_FP16) on a processor without it, and two smaller sets that
// such a processor may lack too: FEAT_RDM (SQRDMLAH, SQRDMLSH) and FEAT_DotProd (SDOT, UDOT)
// (docs/lse.md). Armv8.0 converts between half and single or double precision, so a stub widens the
// operands, does the operation there and rounds the result once to half.
//
// Not as the processor: the cumulative exception bits of FPSR; signalling NaNs, which count as quiet; the
// last bit of a 64-bit fixed-point number of more than 53 digits. FRECPX has no stub.
#pragma once

#include <cstddef>
#include <cstdint>

namespace idroid::fp16 {

// The instruction of Armv8.0 that does what w does, or 0 where it takes more than one.
uint32_t plain_form(uint32_t w);
// Whether w may be what plain_form made of something. Armv8.0 has it, so it cannot have trapped.
bool is_plain(uint32_t w);

// The stub at `at` for w at `site`: does what w does and branches to site + 4. It saves the registers it
// needs below the 128-byte red zone and changes nothing but w's results and FPSR. Returns its size in
// bytes (at most kStubBytes), or 0 where w is none of these or site is out of reach.
constexpr size_t kStubBytes = 192;
size_t emit_stub(uint32_t* out, uint64_t at, uint64_t site, uint32_t w);

}  // namespace idroid::fp16
