# IPAEngine v0.3.19 — forensic investigation handoff (December 29, 2026)

**Completed:** [Read-only root-cause forensic audit](docs/v0.3.19-existing-capture-forensics.md) across actual retained v0.3.7, v0.3.13, v0.3.14, v0.4.1 and v0.3.18 ZIPs, earlier v0.3.15–17 documented diagnostics, and pinned source. The [v0.3.19 plan](docs/v0.3.19-single-run-evidence-plan.md) now requires this evidence gate **before any new performance APK**. No runtime source changes, APK or release in this milestone. No raw private logs committed.

**Verified symptom boundaries:**
- **Audio:** v0.3.18 writer ≈28.3k accepted PCM frames/s over ~46.1s (48k nominal), no rejected/short writes; Android injected ≈12.7 seconds of padding, 504 re-primes, 922 underruns. In 36 matched ~1-second intervals writer queue-delay fraction versus supply Pearson r≈−0.892; 0.4.1 independent trace over 67 intervals r≈−0.869. Scheduling contention is a strong candidate but the exact missed callback/wake/release remains unproven. Writer nice −6; QoS repair took no action.
- **Gameplay:** 4,551 v0.3.18 host-send/Android receive/apply joins show p95≈0.68ms host→receive, p95≈0.017ms receive→apply. The biggest 3.860-s gap predated WebKit content startup, so must **not** be labeled active gameplay; later long gaps overlap compositor Mach waits, but frames continue within some waits. v0.3.17 already proved a post-playable upstream frame pause; first delayed producer/release still unknown.
- **Loading:** historical marked Tiny You waits ~35–46 s, but no v0.3.18 playable marker. MTLCompilerService CPU and 73 matched inbound compiler intent/terminal pairs are not a proven readiness-critical dependency.
- **Reporter bug:** exporter retains 125–127 but schema-3 `report.py` rejects these 50 valid v0.3.18 rows. Parser defect is **offline-fixable without a new APK**.

**Next action (one):** correct and verify offline event-125/126/127 parsing against the retained original ZIP, then finish the specific remaining source/dependency joins. Return **verified causal mechanism** or **precise inaccessible edge and one discriminating hook** for each of audio, gameplay and loading; only then authorize a necessary narrow runtime observation or justified fix. Do not request per-feature A/B trials, build another broad logger, tune blindly, or call an activated toggle an effective fix. Preserve existing JIT improvement and single all-enabled session/one-ZIP user workflow.

---

## Prior v0.3.18 handoff (reference)

**Partial development checkpoint — not installable / not released.** Clean source branch `work/v0.3.18-clean` starts at original upstream `70960304e824a29070440e5e31af3fe80ae77698`; iDroid stays pinned to `4dd8a9ade0fcb81839612122e55c1730877cf5cc`. Follow [approved plan](docs/v0.3.18-experiment-controls-plan.md) and current charter.

- Checked required guest preparation and v0.13 unified-job retirement, preserving upstream damaged-cache recovery, with boot failure reported in Settings/ordinary Share logs. Exact signed APK verification and S20 migration still unverified.
- VersionCode-based fork updater implemented for normal releases; release metadata must be emitted/checked by the future signed release workflow. Direct legacy v0.4.1 transition remains necessary.
- Selectively ported v0.3.2 preload and v0.3.3 live FPS overlay from their original feature commits. Initial Version History & Experiments settings and a bounded Java boot outcome record expose the real preload hook only; no fake toggles. Preserve the already-working upstream standard keyboard (optional historical keyboard modes were never imported on this clean branch).
- Verified pinned overlay staging, firmware tests excluding Sileo and environment-blocked TestFirmwareFD, preload profile validation, JVM release metadata/order tests, and local JVM fake-preference tests for preload snapshot/pending restart/stale outcomes. No Android SDK/NDK build or S20 runtime verification.

**Execution authorization:** Continue autonomously through approved Gates A–D, including CI fixes, signed build and verified normal GitHub Release delivery. Intermediate checkpoints are not stopping points. Pause only for a concrete blocker requiring the owner; complete independent work first. Gate E requires the owner's S20 testing after delivery. [Execution rule](docs/v0.3.18-experiment-controls-plan.md#6-execution-order-and-exclusions).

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
