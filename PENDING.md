# IPAEngine v0.3.18 implementation handoff


## Current corrective checkpoint — drift review (2026-12-29)

The owner-approved [plan](docs/v0.3.18-experiment-controls-plan.md) was revised and verified at `a1834fc6ae33dacc769a9ed88f3a77afa49be0de`: ten real toggles only, no version-history UI, integrated requirements and tests. Technical review corrections require pre-acceptance disposable test APKs in CI, exact-source A–C evidence before persistent signing, the verified v0.4.1 upgrade control and versionCode >103232. Documentation only; no new build/runtime result. The current source still renders version groups and historical entries; remove those and verify the flat Experiments page under gate B.

The previous two signed APKs are **superseded for acceptance**, not normal releases. This checkpoint corrects boot-specific outcome identity and monotonic counters, recorder reattachment/export versus selected preference, prerequisite failure blocking, named failure shutdown, migration program identity, native JSCVT concurrent publication classification, and PCM priority readback. The original iDroid pin, package, signer and ten runtime controls are retained.

Verified locally: staged pinned overlay; full Android Java compilation (only existing Kotlin annotation/deprecation warnings); ARM64 ikernel compilation and link at Android API 33; host GPU return, JIT, conversion/ABI/QoS, advice and shared outcome tests; all 20 report tests; focused Go migration fixtures; JVM tests of actual preference snapshots/migration and checked fwprep process failure, timeout and interruption; pinned keyboard/Back/observer equivalence and panel wire tests. These are not S20 runtime results.

The workflow now runs these regressions and mechanically refuses **a new signed build** while [known A–C acceptance blockers](tools/acceptance/v0.3.18-blockers.txt) remain. It has an exact-artifact in-place upgrade gate and normal-release publication job, both still unrun. The old signed APK is not the corrected source. **Next:** implement the simplified Experiments page and pre-acceptance CI test build, then close every gate A–C requirement (including the listed blockers) with actual corresponding evidence, then let the gated workflow sign, verify upgrade and publish the normal release; verify the exact downloaded asset. Do not clear the gate because compilation passes. No new owner approval is needed for this approved work. Gate E remains S20 testing after verified delivery.

## Historical checkpoints — superseded

The following checkpoints are retained as evidence only; their earlier next actions are superseded by the current checkpoint above.

**Partial development checkpoint — not installable / not released.** Clean source branch `work/v0.3.18-clean` starts at original upstream `70960304e824a29070440e5e31af3fe80ae77698`; iDroid stays pinned to `4dd8a9ade0fcb81839612122e55c1730877cf5cc`. Follow [approved plan](docs/v0.3.18-experiment-controls-plan.md) and current charter.

- Checked required guest preparation and v0.13 unified-job retirement, preserving upstream damaged-cache recovery, with boot failure reported in Settings/ordinary Share logs. Exact signed APK verification and S20 migration still unverified.
- VersionCode-based fork updater implemented for normal releases; release metadata must be emitted/checked by the future signed release workflow. Direct legacy v0.4.1 transition remains necessary.
- Selectively ported v0.3.2 preload and v0.3.3 live FPS overlay from their original feature commits. Initial Version History & Experiments settings and a bounded Java boot outcome record expose the real preload hook only; no fake toggles. Preserve the already-working upstream standard keyboard (optional historical keyboard modes were never imported on this clean branch).
- Verified pinned overlay staging, firmware tests excluding Sileo and environment-blocked TestFirmwareFD, preload profile validation, JVM release metadata/order tests, and local JVM fake-preference tests for preload snapshot/pending restart/stale outcomes. No Android SDK/NDK build or S20 runtime verification.

**Execution authorization:** Continue autonomously through approved Gates A–D, including CI fixes, signed build and verified normal GitHub Release delivery. Intermediate checkpoints are not stopping points. Pause only for a concrete blocker requiring the owner; complete independent work first. Gate E requires the owner's S20 testing after delivery. [Execution rule](docs/v0.3.18-experiment-controls-plan.md#5-execution-order-and-exclusions).

**Next:** port the opt-in recorder and GPU/JIT/CPU/native conversion/IPC/audio/readahead experiments with their required dependencies; complete concurrency-safe native status publication, flag eligibility/failure semantics, migration of legacy preferences, telemetry and UI acceptance, experimental signing/CI workflow and release metadata gates. Continue directly to build/sign/publish the completed implementation; do not release this incomplete checkpoint. Actual S20 validation remains Gate E.

### v0.3.18 integration checkpoint (2026-12-29)
Selected v0.11-reference runtime recorder, GPU trial, JIT, instruction conversion,
QoS, IPC, ABI and advice paths are integrated. Optional pad/speech/trace
UI and sources are excluded, native experiment outcomes use a per-boot shared
status inode and ordinary export, and event 126/127 is retained. The experimental
CI workflow targets this branch, uses exact 0.3.18 display version and a
versionCode above 103114. Build artifacts are for verification only: do not
publish the normal release until gates A–D are actually satisfied.

Local evidence: pinned staging, Java compile, ARM64 kernel compile/link before
final small status/IPC corrections, 20 reporter tests, GPU block release test,
six native host tests, and shared-outcome concurrency/stale-inode test passed.
Remaining: final compilation/CI signature, full paired experiment tests,
preflight/terminal failure coverage and record migration/reattach review,
verified signed APK and normal release. S20 runtime acceptance follows delivery.
This is not a release or complete implementation.

### Signed v0.3.18 testing APK verified
Final source `4e9f9dbd9de69b921d15e163d8c1a10414535d21`, Actions run `52580824083`, artifact `18170631220`. Both test and build jobs successful; independently downloaded archive SHA-256 and APK SHA-256 verified, APK ZIP integrity passed, certificate SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`, package `dev.wenli767.ipaengine.experimental`, versionName `0.3.18`, versionCode `103232`, APK SHA-256 `d7f9298540ac4c3a412b25ab928c89146744928d933ef6079340d3df5449ea2f`. Artifact: https://github.com/wenli767/IpaEngine/actions/runs/52580824083/artifacts/18170631220. Final build includes grouped history, legacy preference cleanup, native failure categories and exact release metadata. The signed artifact is available for testing; exhaustive paired flag/failure-path and install-in-place runtime coverage has not been established, so do not mark Gates A–D fully complete or publish a normal release until the outstanding checks pass. S20 runtime testing remains pending. The previous artifact from run 52580367097 is superseded.

### Direct testing APK delivery
Owner reported ZIP extraction and Library download issues. The identical signed APK is now stored on `downloads/v0.3.18` via delivery run `52588687013`. Direct URL: https://github.com/wenli767/IpaEngine/raw/refs/heads/downloads/v0.3.18/IpaEngine-v0.3.18.apk . Independently downloaded from that URL and SHA-256/size matched the verified artifact (39,444,616 bytes). No new build or normal release was published. Next: confirm installation on the S20; if it still fails, capture the exact package installer error without uninstalling the existing app.
