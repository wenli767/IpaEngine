// SPDX-License-Identifier: GPL-3.0-or-later
#include "jscvt_stub.h"
#include "jscvt_calc.h"
#include "pacga.h"
#include <cstring>

extern "C" {
extern const uint8_t idroid_jscvt_template_begin[];
extern const uint8_t idroid_jscvt_template_end[];
extern const uint8_t idroid_jscvt_template_fmov[];
extern const uint8_t idroid_jscvt_template_resume[];
extern const uint8_t idroid_jscvt_template_fault[];
extern const uint8_t idroid_jscvt_template_site[];
extern const uint8_t idroid_jscvt_template_insn[];
extern const uint8_t idroid_jscvt_template_magic[];
extern const uint8_t idroid_jscvt_template_origin[];
extern const uint8_t idroid_jscvt_template_helper[];
}

namespace idroid::jscvt_stub {

extern "C" int idroid_jscvt_apply(Frame* frame, uint32_t insn) {
  if (!frame || (insn & 0xfffffc00u) != 0x1e7e0000u) return 0;
  const auto r = jscvt_calc::evaluate(frame->source_bits, static_cast<uint32_t>(frame->fpcr));
  if (!r.supported) return 0;  // Return to the original SIGILL emulation path.
  if ((insn & 31u) != 31u) frame->x[insn & 31u] = r.value;
  frame->fpsr |= r.exception;
  frame->nzcv = r.exact ? uint64_t{1} << 30 : 0;
  return 1;
}

namespace {
template <typename T>
void put(uint8_t* out, size_t at, T value) {
  memcpy(out + at, &value, sizeof value);
}
size_t at(const uint8_t* symbol) {
  return reinterpret_cast<uintptr_t>(symbol) - reinterpret_cast<uintptr_t>(idroid_jscvt_template_begin);
}
bool inside(size_t offset, size_t bytes, size_t size) {
  return offset <= size && bytes <= size - offset;
}
} // namespace

size_t emit(uint8_t* out, size_t capacity, uint64_t destination, uint64_t site, uint32_t insn) {
  if (!out || (insn & 0xfffffc00u) != 0x1e7e0000u ||
      reinterpret_cast<uintptr_t>(idroid_jscvt_template_end) <= reinterpret_cast<uintptr_t>(idroid_jscvt_template_begin)) return 0;
  const size_t length = at(idroid_jscvt_template_end);
  if (length > capacity || length > 2048) return 0;
  const size_t fmov = at(idroid_jscvt_template_fmov);
  const size_t resume = at(idroid_jscvt_template_resume);
  const size_t fault = at(idroid_jscvt_template_fault);
  const size_t helper = at(idroid_jscvt_template_helper);
  const size_t original = at(idroid_jscvt_template_insn);
  const size_t origin = at(idroid_jscvt_template_origin);
  const size_t site_at = at(idroid_jscvt_template_site);
  if (!inside(fmov, 4, length) || !inside(resume, 4, length) ||
      !inside(fault, 4, length) || !inside(helper, 8, length) ||
      !inside(original, 4, length) || !inside(origin, 8, length) ||
      !inside(site_at, 8, length)) return 0;
  uint32_t resume_branch = 0;
  if (!pacga::encode_b(destination + resume, site + 4, &resume_branch)) return 0;
  memcpy(out, idroid_jscvt_template_begin, length);
  // FMOV X2, Dn does not change FPSR or NZCV and only reads its source Q.
  put(out, fmov, static_cast<uint32_t>(0x9e660002u | (((insn >> 5) & 31u) << 5)));
  put(out, resume, resume_branch);
  put(out, helper, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&idroid_jscvt_apply)));
  put(out, original, insn);
  put(out, origin, destination);
  put(out, site_at, site);
  return length;
}

bool fallback(uint64_t pc, uint64_t region_lo, uint64_t region_used,
              uint64_t* original_pc, uint32_t* original_insn) {
  const size_t fault = at(idroid_jscvt_template_fault);
  const size_t site_off = at(idroid_jscvt_template_site) - fault;
  const size_t insn_off = at(idroid_jscvt_template_insn) - fault;
  const size_t magic_off = at(idroid_jscvt_template_magic) - fault;
  const size_t origin_off = at(idroid_jscvt_template_origin) - fault;
  if (!original_pc || !original_insn || pc < region_lo || pc - region_lo > region_used ||
      region_used - (pc - region_lo) < origin_off + sizeof(uint64_t)) return false;
  if (*reinterpret_cast<const uint32_t*>(pc) != 0u ||
      *reinterpret_cast<const uint32_t*>(pc + magic_off) != 0x4a534356u) return false;
  uint64_t site = 0, origin = 0;
  uint32_t insn = 0;
  memcpy(&site, reinterpret_cast<const void*>(pc + site_off), sizeof site);
  memcpy(&insn, reinterpret_cast<const void*>(pc + insn_off), sizeof insn);
  memcpy(&origin, reinterpret_cast<const void*>(pc + origin_off), sizeof origin);
  if (origin > pc || pc - origin != fault ||
      (insn & 0xfffffc00u) != 0x1e7e0000u || (site & 3) || !site) return false;
  // A matching metadata marker alone is not proof of a live patch. Reject
  // stale islands and late exceptions after the source word was restored.
  uint32_t expected = 0;
  if (!pacga::encode_b(site, origin, &expected) ||
      __atomic_load_n(reinterpret_cast<const uint32_t*>(site), __ATOMIC_ACQUIRE) != expected)
    return false;
  *original_pc = site;
  *original_insn = insn;
  return true;
}

bool published(uint64_t site,uint32_t original,uint32_t branch,uint64_t region_lo,uint64_t region_used) {
  uint64_t target=0;
  if (!pacga::decode_b(site,branch,&target) || target<region_lo ||
      target-region_lo>region_used) return false;
  const auto offset=target-region_lo;
  const auto site_off=at(idroid_jscvt_template_site);
  if (!inside(offset,at(idroid_jscvt_template_end),region_used) ||
      !inside(offset+site_off,sizeof(uint64_t),region_used)) return false;
  uint64_t embedded=0;
  memcpy(&embedded,reinterpret_cast<const void*>(target+site_off),sizeof embedded);
  if (embedded != site) return false;
  uint64_t prior_site=0;
  uint32_t prior_insn=0;
  return fallback(target+at(idroid_jscvt_template_fault),region_lo,region_used,&prior_site,&prior_insn)
      && prior_site==site && prior_insn==original;
}

} // namespace idroid::jscvt_stub
