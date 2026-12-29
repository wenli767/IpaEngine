# IPAEngine v0.3.19 — causal diagnostic decision (December 29, 2026)

**Completed read-only source/raw-export tracing and offline parser correction; no new APK or performance fix.** [Authoritative forensic evidence and precise next hooks](docs/v0.3.19-existing-capture-forensics.md#6-exact-next-diagnostic-targets--source-validated-decision-dec-29) · [v0.3.19 development plan](docs/v0.3.19-single-run-evidence-plan.md). All affected files are on `work/v0.3.19-single-run-evidence`.

**Reporter corrected:** `tools/performance/report.py` now accepts schema-3 events **125–127 only in valid emitter partitions**, preserving schema-1/2 bounds; focused tests committed. A faithful local replay of this validation accepted all **131,815** records from v0.3.18 and all **223,033** from v0.4.1, including **50 + 69** previously rejected valid event records. **Full repo Python unit tests and exporter integration not yet run.** This does not fix performance.

**Three exact missing causal edges (not generic diagnostics):**

1. **Audio:** The missing pre-kernel **CoreAudio `GetZeroTimeStamp` / `BeginIOOperation` / `DoIOOperation` cycle → write** record (actual callback start and frame count versus expected clock/deadline), matched to the existing PCM writer and Linux scheduler observation. Writer nice −6, priority repair action=already-sufficient, major runnable delay with substantial inserted silence. **Feasibility:** audio HAL is packaged as **prebuilt iOS arm64e** by `scripts/build-apk.sh`; direct callback probing requires a reproducible Xcode/iPhoneOS SDK build/signing path. A kernel-only probe cannot prove why a callback never occurred.
2. **Display:** During v0.3.18 109.998–112.874-s host-send gap, **1,395 WebKit GPU command completions** but only one compositor completion; `gpu-host.log` reports **1 present asked/released in ~2.88 s, 0 dropped and 0 release waits**. The missing edge is **the guest/compositor presenter before `gpu-host.cpp::kPresent` and its exact producer/wait/release**, not Vulkan throughput or Android display apply. Correlate only the actual presenter thread with `ipc.cpp::receive` wake/sender/port generation and next present, with known-active scene evidence.
3. **Loading:** In marked v0.4.1 load (26.325→66.116s), **16/87 compiler inbound intents happened after playability**; compiler traffic/CPU alone is not the readiness gate. The missing edge is the **selected-app/WebKit client request → actual service/cache/network work → matched reply/blocked client release → verified in-game playable marker**, using `ipc.cpp::diagnostic_message` reply right and `ipc.cpp::receive`. Early `ipa-board contentState=2` is not Tiny You playable. v0.3.18's loading duration is unknown without markers.

**Historical regression lesson verified:** Official upstream v0.3.0 added `com.apple.mediaparserd` for app-embedded media, addressing Frenzy's previously stuck Continue. The fork's current [`board.go`](overlay/tools/fwprep/board.go) **already contains it**, along with `audiomxd` and `mediaplaybackd`. Do not alter service profiles based solely on unrelated log errors. In the Dec 29 export, early `iDroidAudio` connection refusals preceded the established active PCM transport; `ikernel.previous.log` contains *prior-boot* WebKit GPU pipeline aborts, neither joined to the current user-visible symptom.

**Source-corrected frame chain:** Low GPU-host `kPresent` rate **does not prove an absent guest swap**. The [actual framebuffer path](overlay/kernel/iokit.cpp) is `selector 4/5 SwapBegin/SwapEnd → swap_end (eventless coalescing possible) → show_swaps worker (event/compose waits possible) → present → GPU host kPresent → Android apply`. The one decisive missing measure for post-playable frame stalls is a bounded join by swap/actor generation across those boundaries and exact wait/release reasons. A frame may be coalesced or held even when the host reports no GPU present wait. [Expanded source audit](docs/v0.3.19-existing-capture-forensics.md#historical-control--the-v030-missing-service-correction).

**Next action (one):** confirm feasible source-level observation at `iokit.cpp::SwapEnd/swap_end/show_swaps/present` and the named audio HAL callback and app loading consumer/reply path; specify per-edge falsifying outcomes. Make **no** performance changes until one implicated blocking dependency is demonstrated. The existing parser fix is committed but full Python tests are not verified in this environment (GitHub checkout unavailable due DNS); do not mark test gates passed. If further device evidence is unavoidable, combine minimal bounded hooks in **one** normal all-features-ON run and one Share logs ZIP; no per-feature A/B or generic profiler.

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
