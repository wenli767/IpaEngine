# IPAEngine fork — current handoff

**Active next milestone: v0.4 — reviewed iDroid v0.13 migration and performance plan, not implemented.** [Implementation plan](https://github.com/wenli767/IpaEngine/blob/work/v0.4-idroid-migration/docs/v0.4-implementation-plan.md) · [Handoff](https://github.com/wenli767/IpaEngine/blob/work/v0.4-idroid-migration/PENDING.md). Owner accepts complete reinstall if upgrade fails, no mandatory backup/rollback; ordinary upgrade preferred and loss risk disclosed before any owner action. Technical review F-1, F-3–F-6 resolved at planning level; F-2 rollback requirement withdrawn. Explicit unified installer daemon/registration, CI, full overlay integrity, separate Frenzy original-flow and signed-in checks, paired Tiny You measurements. Preserve custom JIT, v0.3 media/keypad prefetch, v0.3.1 keyboard workaround and lightweight app mode. **Next:** Stage A verified dependencies, baseline/device eligibility and overlay/patch reconciliation. v0.3.17 remains latest signed control. No source, pin, APK, owner test or release at this checkpoint. [Prior v0.3.18 evidence](https://github.com/wenli767/IpaEngine/blob/work/v0.3.18-performance-fixes/docs/v0.3.18-performance-fix-plan.md).

**v0.3.17 is the latest signed, S20-captured experimental build; no confirmed performance improvement.** [Download v0.3.17 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52443408897/artifacts/18113016234) (source `a760a8b955e06f4373bdc2de2b82f065d63c705e`, versionCode 103052). CI, signing, identity and downloaded checksums verified. [Active handoff and device findings](https://github.com/wenli767/IpaEngine/blob/work/v0.3.17-root-cause-closure/PENDING.md) document 119 actual PCM writer scheduler observations: 6.05 s runnable queue delay over a 38.38 s gameplay window, strongly inversely associated with supply. Compiler inbound edges now match, but readiness dependency unproven; loading 45.56 s and delivery cadence worse in an unmatched cache/workload capture, worst upstream frame gap 4.049 s overlapping WebKit semaphore wait. Owner subjective result not supplied. **Next action:** investigate actual writer policy/capability and feasible targeted correction, then remaining compiler readiness and upstream producer dependencies from evidence. No speculative build or performance claim. See [corrective plan](https://github.com/wenli767/IpaEngine/blob/work/v0.3.17-root-cause-closure/docs/v0.3.17-root-cause-closure-plan.md). Experimental code remains on work branch; no release. The notes below describe historical main-branch baseline.

## Historical main-branch handoff

**Status (2026-12-27):** The v0.2.1 plan has been revised and all four Technical Review findings are **resolved at the planning level**. **v0.2.1 is not implemented, installed or released.** The fork's source baseline remains upstream IPAEngine v0.2.0 merged at `5bf7c48c53803c3a44c30a68040a364d55e5d90e`; no S20 tests of v0.2.1 exist.

## Next action

**Implementation (owner-assigned developer/agent):** Follow the updated [v0.2.1 implementation plan](docs/v0.2.1-implementation-plan.md) on a working branch, starting with **side-by-side package/signing/update safety and the exact S20 baseline**. Then implement the validated five-service `fwprep` interface and bounded diagnostics, build one signed fork APK, test on the S20, and present the verified evidence for owner release approval. The [Technical Review](docs/v0.2.1-technical-review.md) is closed **for planning only**. Do not announce a Frenzy fix or tag a release based on documents or build success alone.

## Current scope

- **Target:** Galaxy S20 (Snapdragon 865), Frenzy v1.117.0.
- **Planned v0.2.1:** reversible controls for five experimental iOS services and bounded, shareable per-app diagnostic logging, both disabled by default.
- **Known behavior:** IPAEngine v0.2.0 shows Frenzy's intro but Continue does not advance. A separate full iDroid run reached SMS verification; it is not a controlled same-device comparison.
- **Test safety:** Check the existing installation's signing certificate, fork update endpoint, and package identity **before** test APK installation. Never uninstall an existing IPAEngine or discard its iOS root merely to try a debug build.
- **Source of details:** [Frenzy investigation](docs/frenzy-compatibility-notes.md), [implementation plan](docs/v0.2.1-implementation-plan.md), [Technical Review](docs/v0.2.1-technical-review.md), [build/overlay guide](docs/overlay.md).

## Completion handoff rule

When a milestone actually changes, update this file with the exact checked commit, real build/device evidence, unresolved blockers, and **one next role/action**. Use Git history for completed tasks and avoid a parallel activity log. This file records state; it is not approval to release or contact upstream.
