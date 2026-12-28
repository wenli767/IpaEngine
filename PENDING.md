# IPAEngine fork — current handoff

**Experimental implementation active at [work/v0.3.13-jit-max-protection](https://github.com/wenli767/IpaEngine/tree/work/v0.3.13-jit-max-protection).** Read its [PENDING.md](https://github.com/wenli767/IpaEngine/blob/work/v0.3.13-jit-max-protection/PENDING.md) for current code, CI status and the one next action. **v0.3.12 remains the last device-tested build**, with evidence in its [historical handoff](https://github.com/wenli767/IpaEngine/blob/work/v0.3.12-jit-lifecycle/PENDING.md). v0.3.13 has not been verified on the S20. The older handoff below describes this main branch's historical v0.2.1 planning state; no experimental code is merged into main.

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
