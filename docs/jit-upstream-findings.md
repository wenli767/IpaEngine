# WebKit JIT on Android: memory-protection handling and PAuth trap findings

**Technical findings — December 28, 2026.** An experimental improvement from an [IPAEngine fork](https://github.com/wenli767/IpaEngine) based on iDroid. This is a report of one device investigation, **not** an official iDroid release or a proven performance fix for other devices.

For later S20 captures, including the two v0.3.17 packages and the limits of the short standalone samples, see [JIT evidence by build](investigation/cpu-jit.md). This source analysis retains its original revision scope.

## Overview: what we found and why it matters

We have been trying to make iOS apps run more smoothly on a **Samsung Galaxy S20 (Snapdragon 865, Android 13)** using IPAEngine, which builds on iDroid. One possible performance cost on processors without hardware **pointer authentication (PAuth)** support is that certain iOS instructions have to be handled in software, repeatedly. iDroid already reduces that overhead in much of the normal application code, but code generated at runtime by **WebKit's JavaScript engine (JIT)** needs different handling.

While investigating, we found that iDroid's Mach VM code **reports success for certain requests to restrict a memory mapping's maximum permissions without remembering or enforcing those limits**. For our experimental JIT optimization, we needed to establish that WebKit's separate executable and writable memory views were genuinely restricted before safely rewriting eligible instructions. We implemented a narrow, **opt-in** mechanism to track and verify these views, then patch eligible authenticated branches through the existing shared writable mapping. This is **not** a general-purpose change to executable-memory permissions.

**What the phone's diagnostic logs showed:**

- In an **earlier experiment**, none of the JIT branch rewrites activated. With the **new experimental handling**, at least **32,768 instructions were patched**.
- The **estimated rate of PAuth trap attempts** dropped from about **471,000 to 7,600 per second** in sampling-based measurements, roughly **98.4% lower**. These were **different, unmatched runs**, not a controlled performance test.
- Gameplay was reported to feel smoother, but substantial loading, frame stutters and audio interruptions remained. **We have not proved that the patch caused a specific frame-rate improvement.**

**Why share it?** The memory-protection discrepancy is visible in upstream source, and this experiment suggests a useful path for JIT instruction rewriting on devices lacking hardware PAuth. The two contributions should be reviewed separately. We have **not** reproduced an independent user-visible failure on unmodified current iDroid, or tested this patch against its latest source.

**About version numbers:** Later sections refer to our fork's **v0.3.12 (earlier experiment)** and **v0.3.13 (experimental maximum-protection change)**. These are **IPAEngine fork versions, not iDroid releases**. The exact source revision, device observations, method and limitations appear below for anyone who wants to inspect or reproduce the work.

## Technical background and existing upstream work

On ARM64 Android hosts without pointer authentication (PAuth), iDroid's `ikernel` handles certain guest ARM authenticated branch/return instructions through a signal/emulation path. iDroid already rewrites eligible instructions in **dyld cache and ordinary Mach-O executable pages**; dynamically generated WebKit JavaScriptCore (JSC) code in **shared JIT aliases** is a different case.

Upstream work already covers important prerequisites:

- [iDroid #97](https://github.com/tiann/iDroid/pull/97) established shared backing for WebKit's anonymous JIT aliases.
- [iDroid #1126](https://github.com/tiann/iDroid/pull/1126) rewrites trapped instructions in ordinary executable-image pages, not arbitrary JIT code.
- [iDroid #4870](https://github.com/tiann/iDroid/pull/4870) addresses population of JSC's sparse JIT memory; it does not replace guest maximum-protection handling.

**Verified upstream source discrepancy (iDroid commit [`cbbd0319d09d`](https://github.com/tiann/iDroid/commit/cbbd0319d09d1d1a7431fda25e5653d49c6e210e), checked 2026-12-28):** [`kernel/mach.cpp`](https://github.com/tiann/iDroid/blob/cbbd0319d09d1d1a7431fda25e5653d49c6e210e/kernel/mach.cpp) handles `M__kernelrpc_mach_vm_protect_trap` with `set_maximum=true` by immediately returning `KERN_SUCCESS`; [`kernel/mig.cpp`](https://github.com/tiann/iDroid/blob/cbbd0319d09d1d1a7431fda25e5653d49c6e210e/kernel/mig.cpp) does the same for `MIG_mach_vm_protect`. Neither handler records/enforces the new ceiling, and the basic-info region path supplies a hard-coded maximum of 7. This is a **source-verified guest VM semantics discrepancy**. Whether it causes a standalone user-visible failure on current stock iDroid has **not** been independently reproduced; the observed consequence described below is that our **fork's optional optimization** could not safely activate until the narrow path was implemented.

## Technical mechanism: why split JIT aliases matter

**API and firmware-version qualification:** Public WebKit [`ExecutableAllocator.cpp`](https://github.com/WebKit/WebKit/blob/main/Source/JavaScriptCore/jit/ExecutableAllocator.cpp) explicitly calls **`vm_protect(mach_task_self(), ..., true, RX/RW)`** for separated-JIT views; it does **not** directly show a call to `mach_vm_protect`. iDroid's current [generated Mach MIG names](https://github.com/tiann/iDroid/blob/cbbd0319d09d1d1a7431fda25e5653d49c6e210e/kernel/gen/mig_names.inc) include `MIG_mach_vm_protect` but not a separate `MIG_vm_protect` entry. We have **not independently traced** how the guest's `vm_protect` call is dispatched through the specific firmware/library interface into those handlers, nor confirmed that the public WebKit revision precisely matches the installed firmware. The device logs nevertheless show the fork receiving and successfully handling matched RX/RW maximum requests. These are separate observations, not proof of a specific guest symbol-to-handler path.

Public WebKit sources ([JSC `ExecutableAllocator.cpp`](https://github.com/WebKit/WebKit/blob/main/Source/JavaScriptCore/jit/ExecutableAllocator.cpp) and [WTF `OSAllocatorPOSIX.cpp`](https://github.com/WebKit/WebKit/blob/main/Source/WTF/wtf/posix/OSAllocatorPOSIX.cpp)) describe separated writable/executable JIT heaps. The lifecycle represented in our host tests is:

1. Reserve a guest `MAP_JIT` region, potentially replace its guard pages with fixed mappings, and make a **non-copy shared alias** of the interior.
2. Initially the candidate mappings can still be RWX; requesting RX/RW rights at alias-creation time rejects a valid candidate prematurely.
3. Public WebKit calls `vm_protect(..., set_maximum=true, ...)` for **RX** and **RW** ceilings on the separate views; fork device markers independently show the corresponding matched maximum-narrowing activity, without establishing the exact intervening guest dispatch path.
4. A rewriting optimization should arm **only after** both current host views really have their intended permissions, the same backing, valid guest maximum ceilings, and compatible mapping generations. Merely acknowledging `set_maximum` with success does not establish these conditions.

Our v0.3.12 lifecycle correction handled the guard-page and initially-RWX-alias cases, but the Galaxy S20 run showed a tracked candidate that never became eligible: **zero activations/patch milestones**. Comparing that result to the source-verified upstream maximum-protection no-op and the public WebKit protection requests gave a testable hypothesis, **not a fully verified call-chain trace**. v0.3.13 then recorded successful maximum-protection handling and patch activation **on the device**. This demonstrates that our mechanism was exercised there; it does not prove every app uses the same path.

## Implementation details (exact tested revision)

The tested source is [IPAEngine commit `29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d`](https://github.com/wenli767/IpaEngine/commit/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d), from the [v0.3.13 experiment](https://github.com/wenli767/IpaEngine/tree/work/v0.3.13-jit-max-protection). The implementation is an **opt-in narrow compatibility path**, not complete XNU maximum-protection support:

- [`overlay/kernel/jit_pauth.h`](https://github.com/wenli767/IpaEngine/blob/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d/overlay/kernel/jit_pauth.h): tracks proven `MAP_JIT` origins, partial guard replacement, non-copy shared aliases, per-view maximum ceilings, generation/invalidation state, and permitted instruction substitutions.
- [`overlay/kernel/isa_compat.cpp`](https://github.com/wenli767/IpaEngine/blob/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d/overlay/kernel/isa_compat.cpp): validates exact current VMA rights and shared backing; reserves ceilings before host changes; commits after successful `mprotect` and readback; only then allows patching an already-emulated authenticated branch/return through the verified shared writable alias using compare-and-swap and instruction-cache synchronization.
- [`overlay/kernel/mach.cpp`](https://github.com/wenli767/IpaEngine/blob/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d/overlay/kernel/mach.cpp) and [`overlay/kernel/mig.cpp`](https://github.com/wenli767/IpaEngine/blob/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d/overlay/kernel/mig.cpp): route the opt-in maximum-protection requests and preserve observed guest current/max reporting for affected views; ordinary unrelated paths retain the pinned baseline behavior.

The patch gate requires same-process proven shared aliases, real RX/RW views and suitable host/guest CPU feature conditions. Unproven ranges and stale/concurrent/partial mutations fail closed. It does **not** grant new RWX permissions, patch private copies, rewrite all JIT code, emulate PACGA, or eliminate FJCVTZS traps. The guest still runs with correct fallback emulation when the opt-in patch is ineligible.

## Device measurements (private captures summarized; no raw logs shared)

**Device:** Galaxy S20 SM-G981U1, Snapdragon 865, Android 13. **Guest workload:** WebKit-based Tiny You scene in Frenzy. **Fork baseline:** pinned iDroid v0.11; JIT toggle enabled; exact signed build `0.3.13-test.29319ec` (versionCode 103047). Captured **2026-12-28**. These are measurements from two **unmatched fork experiments**, not an upstream iDroid A/B test.

| Observation | Earlier fork test (v0.3.12) | Modified fork test (v0.3.13) |
| --- | ---: | ---: |
| JIT eligible alias/patch milestones | 0 patches | ≥32,768 patches |
| Device-verified RX/RW maximum-protection activation | No | Yes |
| Estimated address-PAuth trap attempts/sec in sampled WebKit main actor | ~471,000 | ~7,600 |
| WebKit-main kernel CPU per elapsed second, measured over different spans | ~0.56 s/s | ~0.12 s/s |
| Delivered frames/sec, first 20 s after playable | ~36.1 | ~47.95 |

In the v0.3.13 107.37-second trace, RX maximum narrowing completed at about 23.123 s and RW maximum narrowing at 23.170 s; first patch at 23.981 s; the ≥32,768 patch milestone was reached by 59.926 s. The **~98.4% value is a comparison of extrapolated, sampling-normalized PAuth trap attempt rates, not a measured gameplay or FPS improvement**. These are **different, unmatched captures** (interaction and other conditions vary); the earlier version also performed costly signal-handler diagnostic scans that v0.3.13 removed, so the kernel CPU reduction cannot all be assigned to JIT patching. Delivered frames are not necessarily unique visible updates. The owner reported smoother play in v0.3.13, but measurable gameplay stalls persisted. No controlled, same-build toggle-off/on A/B test establishes causal FPS gain.

A later [v0.4.0 migration capture](https://github.com/wenli767/IpaEngine/blob/work/v0.4-idroid-migration/PENDING.md) also recorded JIT activation and ≥32,768 patches with iDroid v0.13, but the broader application still had lag/audio complaints and a graphics regression. **Do not claim an end-to-end game fix.**

## Tests and safety boundaries

[The host regression test](https://github.com/wenli767/IpaEngine/blob/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d/tools/performance/jit-pauth-test.cpp) covers guard-page replacements; candidate alias formation before RX/RW; incorrect and unknown maximum requests; capacity/ceiling reservation; failed, partial, overlapping and concurrent protection; stale pairs, unmap/remap and address reuse; host shared-mapping `mprotect`; and compare-and-swap of an eligible instruction under concurrent attempts. The v0.3.13 CI host tests and signed build passed. The tested fork uses a pinned **iDroid v0.11** baseline; no equivalent integration test of this implementation against **current upstream iDroid at `cbbd0319d09d`** or independent stock-upstream device reproduction was performed. These checks do **not** establish current-main integration, universal XNU maximum-protection semantics, or verification on different devices/guest versions.

Release-safe upstream work would require ABI/host regression tests of guest current/maximum semantics, invalid and repeated requests, both Mach trap and MIG paths, failed host changes, remap/fork/unmap races, guest `vm_region` results and replayed JIT code. Keep opt-in gating until broader correctness and compatibility are established.

## Suggested upstream scope

**Separate the source-verified VM discrepancy from the fork's optional optimization.** The former deserves upstream discussion on its own terms (with kernel/API dispatch and stock-upstream guest tests still to establish impact); the latter is an experimental compatibility/performance extension and should not be treated as proof of a current stock-iDroid gameplay bug. Prefer review in two independently assessable pieces:

1. **Mach VM maximum-protection correctness for validated shared JIT views**, including coherent query/enforcement and regression tests. Maintainers can decide whether to generalize beyond the narrow proven mappings.
2. **Optional PAuth branch/return rewrite for eligible shared WebKit JIT aliases**, using the verified protection/readiness contract. No blanket executable-memory permission changes or changes to the private-copy rewrite used for Mach-O images.

No Apple firmware, private IPA, raw diagnostic archive, personal account content, or proprietary assets are provided. The fork code carries `GPL-3.0-or-later`; a future upstream PR should conform to [iDroid's contribution rules](https://github.com/tiann/iDroid/blob/main/CONTRIBUTING.md), including clean-room requirements and DCO sign-off. This document and the existing fork are **evidence/reference material, not a submitted upstream patch**.
