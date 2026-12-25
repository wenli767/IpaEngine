// SPDX-License-Identifier: GPL-3.0-or-later

// The part of old_cpu.h that needs the loader's own variables. loader.cpp includes it once, inside
// idroid::loader, after reserve_pacga_regions. It uses g_exec_maps, g_ro_ranges, g_pacga_keep,
// g_pacga_lock (held while code is rewritten), image_text, kCoreCrypto and kPacgaRegionBytes.

namespace {

// The stubs for instructions this processor lacks (kernel/stubs.h).
bool write_stub(uint64_t addr, const void* bytes, size_t n, bool cache) {
  return vm::write_code(addr, bytes, n, cache);
}

// Memory for stubs of an image that is not the cache's, after it or before it.
uint64_t near_stub(uint64_t site, size_t bytes) {
  constexpr uint64_t kStep = 0x1000000, kReach = 0x7000000;  // 16 MiB, 112 MiB
  for (uint64_t off = 0; off <= kReach; off += kStep)
    for (const uint64_t hint : {site + off, site - off}) {
      if (hint < vm::kGuestLo) continue;
      const uint64_t lo = vm::allocate(bytes, hint);
      if (!lo) continue;
      const uint64_t far = lo > site ? lo + bytes - site : site - lo;
      if (far <= kReach && mmap(reinterpret_cast<void*>(lo), bytes, PROT_READ | PROT_EXEC,
                                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED) {
        memobj::bump_maps_gen();
        return lo;
      }
      vm::mark(lo, bytes, false);
    }
  return 0;
}

stubs::Sites g_stub_sites({write_stub, near_stub});

// Memory for stubs in the gap after each part of the shared cache, after PACGA's (reserve_pacga_regions).
constexpr uint64_t kStubRegionBytes = 0x180000;  // 1.5 MiB: some 20,000 stubs
void reserve_stub_regions() {
  if (!old_cpu::needed()) return;
  g_stub_sites.reset();
  if (!g_pacga_keep.hi) g_pacga_keep = image_text(kCoreCrypto);
  for (int i = 0; i < g_nexec_maps; ++i) {
    uint64_t lo = vm::round_up(g_exec_maps[i].hi);
    if (isa_compat::pacga_stubs()) lo += kPacgaRegionBytes;
    if (lo < vm::kSharedRegionBase || lo + kStubRegionBytes > vm::kNestingStart) continue;
    if (g_nro_ranges >= kMaxRoRanges || !vm::claim_if_free(lo, kStubRegionBytes)) continue;
    if (mmap(reinterpret_cast<void*>(lo), kStubRegionBytes, PROT_READ | PROT_EXEC,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED ||
        !g_stub_sites.add_cache_region(lo, lo + kStubRegionBytes)) {
      vm::mark(lo, kStubRegionBytes, false);
      continue;
    }
    g_ro_ranges[g_nro_ranges++] = {lo, lo + kStubRegionBytes};
  }
  ILOG(kLoad, "stubs for%s: %d regions beside %d code mappings", old_cpu::lacks(), g_stub_sites.regions(), g_nexec_maps);
}

}  // namespace

uint64_t enter_stub(uint64_t site, uint32_t insn, bool in_image) {
  bool cache = false;
  for (int i = 0; i < g_nexec_maps && !cache; ++i)
    cache = site >= g_exec_maps[i].lo && site + 4 <= g_exec_maps[i].hi;
  const bool keep = site >= g_pacga_keep.lo && site < g_pacga_keep.hi;
  // Not at the same time as patch_pacga: both make the code writable for a moment.
  while (g_pacga_lock.test_and_set(std::memory_order_acquire)) sched_yield();
  const uint64_t to = g_stub_sites.enter(site, insn, cache ? !keep : in_image, cache);
  const uint64_t sites = g_stub_sites.rewritten();
  g_pacga_lock.clear(std::memory_order_release);
  if (!to) logf("ikernel: stubs: no room for %#x at %#llx", insn, (unsigned long long)site);
  else if ((sites & 1023) == 1) ILOG(kLoad, "stubs: %llu sites, %d regions", (unsigned long long)sites, g_stub_sites.regions());
  return to;
}

bool is_stubbed(uint64_t site, uint32_t insn) { return g_stub_sites.is_ours(site, insn); }

void reset_code_lock() { g_pacga_lock.clear(); }

void forget_image_stubs() {
  if (old_cpu::needed()) g_stub_sites.reset_images();
}
