// SPDX-License-Identifier: GPL-3.0-or-later

#include "old_cpu.h"

#include <asm/hwcap.h>
#include <sys/auxv.h>

#include <cstdio>

namespace idroid::old_cpu {
namespace {

struct Lacks {
  char names[32] = "";
  bool any = false;

  Lacks() {
    const unsigned long hwcap = getauxval(AT_HWCAP);
    const auto lacks = [hwcap](unsigned long bits) { return (hwcap & bits) != bits; };
    const bool lse = lacks(HWCAP_ATOMICS), fp16 = lacks(HWCAP_FPHP | HWCAP_ASIMDHP);
    const bool rdm = lacks(HWCAP_ASIMDRDM), dot = lacks(HWCAP_ASIMDDP);
    any = lse || fp16 || rdm || dot;
    snprintf(names, sizeof names, "%s%s%s%s", lse ? " LSE" : "", fp16 ? " FP16" : "", rdm ? " RDM" : "",
             dot ? " DotProd" : "");
  }
};
const Lacks g_lacks;

}  // namespace

bool needed() { return g_lacks.any; }
const char* lacks() { return g_lacks.names; }

bool emulate(mcontext_t& m, uint32_t insn, bool in_image) {
  if (!stubs::known(insn)) return loader::is_stubbed(m.pc, insn);
  const uint64_t to = loader::enter_stub(m.pc, insn, in_image);
  if (to) m.pc = to;
  return to != 0;
}

}  // namespace idroid::old_cpu
