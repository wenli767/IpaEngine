# kernel: Mach VM set_maximum requests return success without maximum-protection tracking

## Source-verified discrepancy

At iDroid [`cbbd0319d09d`](https://github.com/tiann/iDroid/commit/cbbd0319d09d1d1a7431fda25e5653d49c6e210e) (checked 2026-12-28), the [Mach trap](https://github.com/tiann/iDroid/blob/cbbd0319d09d1d1a7431fda25e5653d49c6e210e/kernel/mach.cpp) `M__kernelrpc_mach_vm_protect_trap` and [MIG handler](https://github.com/tiann/iDroid/blob/cbbd0319d09d1d1a7431fda25e5653d49c6e210e/kernel/mig.cpp) `MIG_mach_vm_protect` both acknowledge `set_maximum=true` without recording or enforcing the requested maximum. The MIG basic VM region info path also returns a hard-coded maximum of 7. This differs from the advertised guest VM protection semantics.

I **have not independently reproduced a user-visible failure on unmodified current iDroid**. I'm raising the VM semantics discrepancy for discussion, not claiming a general WebKit crash or gameplay regression.

## Why it matters to a potential JIT optimization

Public [WebKit JavaScriptCore source](https://github.com/WebKit/WebKit/blob/main/Source/JavaScriptCore/jit/ExecutableAllocator.cpp) uses non-copy shared JIT aliases and calls **`vm_protect(..., set_maximum=true, ...)`** to narrow the executable view to RX and writable view to RW. **The guest library/API dispatch from this `vm_protect` call to iDroid's specifically named Mach trap/MIG handlers has not yet been traced**; this source correspondence is a hypothesis, not a verified call-chain claim. The public WebKit revision may differ from the firmware under test.

Existing upstream work already handles JIT shared backing (#97) and non-JIT Mach-O page PAuth rewrites (#1126). This report concerns different behavior: **maximum-protection bookkeeping for shared JIT views**.

## Evidence from an experimental IPAEngine fork

On a Samsung Galaxy S20 (SM-G981U1, Snapdragon 865, Android 13), an **opt-in** fork with iDroid v0.11-based code exercised a narrow maximum-protection implementation during a WebKit-heavy scene on 2026-12-28:

- Previous v0.3.12 run: zero eligible JIT branch-patch milestones.
- v0.3.13: device markers confirmed successful matched RX/RW maximum narrowing and **at least 32,768** authenticated branch/return patches through validated shared aliases.
- Extrapolated, sampling-normalized WebKit-main PAuth trap attempts were approximately **471k/s vs 7.6k/s** in *unmatched captures* (~98.4% lower estimate); this is **not** a controlled frame-rate or gameplay performance result. Diagnostic overhead also changed.

The fork guards mapping identity, host permissions, ceilings, replacement/race invalidation, and atomic instruction replacement; it does not broadly implement XNU VM semantics. Fork CI/host tests passed; **no port/test of this code on current iDroid main has been performed**. Remaining game stalls, loading, and audio problems are outside this report.

**Details:** [Technical findings, source links, host tests and evidence limitations](https://github.com/wenli767/IpaEngine/blob/main/docs/jit-upstream-findings.md) · [Exact tested source revision](https://github.com/wenli767/IpaEngine/commit/29319ec0fc6c2c3ca11cc35fc87f47ebf8a6f14d).

## Suggested upstream scope

Would it make sense to address the **maximum-protection semantics** independently, with focused guest ABI/current-vs-maximum/invalid-range/remap tests, then consider an **optional shared-JIT PAuth rewrite** as a separate PR? I can prepare isolated upstream-compatible patches with tests rather than propose importing the fork's overlay.

No private diagnostic archives, firmware assets or proprietary app files are attached. **This issue is a proposal; it is not a submitted code fix.**
