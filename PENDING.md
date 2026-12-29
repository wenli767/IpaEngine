# IPAEngine fork — current handoff

**v0.3.16 is the latest S20-tested build; owner reports no noticeable gameplay or loading improvement.** The [active handoff](https://github.com/wenli767/IpaEngine/blob/work/v0.3.16-gameplay-performance/PENDING.md) tracks the [v0.3.17 corrective root-cause closure plan](https://github.com/wenli767/IpaEngine/blob/work/v0.3.16-gameplay-performance/docs/v0.3.17-root-cause-closure-plan.md), planned only, and the prior v0.3.16 implementation outcomes. Source commit `593f3dfb4089a85bd891b7a465919d0e409350da`; [experimental build #51](https://github.com/wenli767/IpaEngine/actions/runs/52435336003). First device capture shows improved delivery metrics but no owner-observed benefit. Causal attribution unverified; audio undersupply and loading remain open. Experimental code stays on its work branch. The notes below describe the historical main-branch baseline.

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
