// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace idroid::jscvt_calc {

// Exact integer-only FJCVTZS semantics shared by the SIGILL emulator and any
// native stub. Never use a native FP conversion here: FCVTZS saturates whereas
// FJCVTZS converts modulo 2^32, sets Z on exact signed conversion, and records
// IOC/IXC/IDC in FPSR. No host rounding-mode side effects.
struct Result {
  uint32_t value;
  uint32_t exception;
  bool exact;
  bool supported;
};
constexpr Result evaluate(uint64_t bits, uint32_t fpcr) {
  if (fpcr & 3u) return {0, 0, false, false}; // FPCR.AH/FIZ alternate modes
  constexpr uint32_t kInvalid = 1u, kInexact = 1u << 4, kInputDenormal = 1u << 7;
  const unsigned exponent = static_cast<unsigned>((bits >> 52) & 0x7ff);
  const uint64_t fraction = bits & ((uint64_t{1} << 52) - 1);
  const bool negative = bits >> 63;
  uint32_t result = 0, exception = 0;
  bool exact = bits == 0;
  if (exponent == 0x7ff) {
    exception = kInvalid;
  } else if (exponent < 1023) {
    if (exponent || fraction)
      exception = exponent == 0 && (fpcr & (1u << 24)) ? kInputDenormal : kInexact;
  } else {
    const unsigned shift = exponent - 1023;
    const uint64_t significand = (uint64_t{1} << 52) | fraction;
    uint64_t magnitude = 0;
    bool integral = true;
    if (shift < 52) {
      const unsigned right = 52 - shift;
      magnitude = significand >> right;
      integral = (significand & ((uint64_t{1} << right) - 1)) == 0;
    } else if (shift < 84) {
      magnitude = significand << (shift - 52);
    }
    result = static_cast<uint32_t>(negative ? uint64_t{0} - magnitude : magnitude);
    const bool in_range = shift <= 31 && magnitude <= (negative ? 0x80000000ull : 0x7fffffffull);
    exception = !in_range ? kInvalid : !integral ? kInexact : 0;
    exact = exception == 0;
  }
  return {result, exception, exact, !(fpcr & (exception << 8))};
}

} // namespace idroid::jscvt_calc
