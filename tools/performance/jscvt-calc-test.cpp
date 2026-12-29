// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../overlay/kernel/jscvt_calc.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
using idroid::jscvt_calc::evaluate;

struct V { uint64_t bits; uint32_t fpcr; uint32_t value, except; bool exact, supported; };
int main() {
  constexpr V cases[] = {
    {0x0000000000000000ull, 0, 0, 0, true, true},  // +0
    {0x8000000000000000ull, 0, 0, 0, false, true}, // -0 not exact
    {0x3ff0000000000000ull, 0, 1, 0, true, true},
    {0xbff0000000000000ull, 0, 0xffffffffu, 0, true, true},
    {0x400d99999999999aull, 0, 3, 0x10, false, true}, // +3.7
    {0x41dfffffffc00000ull, 0, 0x7fffffff, 0, true, true},
    {0x41e0000000000000ull, 0, 0x80000000u, 1, false, true}, // +2^31 invalid
    {0x41f0000000000000ull, 0, 0, 1, false, true}, // +2^32 wraps
    {0xfff0000000000000ull, 0, 0, 1, false, true}, // -inf
    {0x7ff8000000000000ull, 0, 0, 1, false, true}, // NaN
    {0x0000000000000001ull, 0, 0, 0x10, false, true}, // denormal
    {0x0000000000000001ull, 1u << 24, 0, 0x80, false, true},
    {0x7ff8000000000000ull, 1u << 8, 0, 1, false, false}, // trap
    {0x3ff0000000000000ull, 1, 0, 0, false, false}, // alternate FP mode
  };
  for (const auto& test : cases) {
    auto x = evaluate(test.bits, test.fpcr);
    assert(x.value == test.value);
    assert(x.exception == test.except);
    assert(x.exact == test.exact);
    assert(x.supported == test.supported);
  }
  // The result of >2^53 integer conversion is always modulo 2^32;
  // an invalid conversion may still write the 32-bit modular result.
  for (unsigned shift = 53; shift < 84; ++shift) {
    uint64_t bits = (uint64_t{1023 + shift} << 52);
    auto x = evaluate(bits, 0);
    assert(x.value == 0 && x.exception == 1 && !x.exact && x.supported);
  }
  puts("FJCVTZS exact/modulo/FPCR exception reference vectors passed");
}
