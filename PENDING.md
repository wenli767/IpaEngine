# IPAEngine v0.3.18 implementation handoff

**Partial development checkpoint — not installable / not released.** Clean source branch `work/v0.3.18-clean` starts at original upstream `70960304e824a29070440e5e31af3fe80ae77698`; iDroid stays pinned to `4dd8a9ade0fcb81839612122e55c1730877cf5cc`. Follow [approved plan](docs/v0.3.18-experiment-controls-plan.md) and current charter.

- Checked required guest preparation and v0.13 unified-job retirement, preserving upstream damaged-cache recovery, with boot failure reported in Settings/ordinary Share logs. Exact signed APK verification and S20 migration still unverified.
- VersionCode-based fork updater implemented for normal releases; release metadata must be emitted/checked by the future signed release workflow. Direct legacy v0.4.1 transition remains necessary.
- Selectively ported v0.3.2 preload and v0.3.3 live FPS overlay from their original feature commits. Initial Version History & Experiments settings and a bounded Java boot outcome record expose the real preload hook only; no fake toggles. Preserve the already-working upstream standard keyboard (optional historical keyboard modes were never imported on this clean branch).
- Verified pinned overlay staging, firmware tests excluding Sileo and environment-blocked TestFirmwareFD, preload profile validation, JVM release metadata/order tests, and local JVM fake-preference tests for preload snapshot/pending restart/stale outcomes. No Android SDK/NDK build or S20 runtime verification.

**Next:** port the opt-in recorder and GPU/JIT/CPU/native conversion/IPC/audio/readahead experiments with their required dependencies; complete concurrency-safe native status publication, flag eligibility/failure semantics, migration of legacy preferences, telemetry and UI acceptance, experimental signing/CI workflow and release metadata gates. Do not build or publish a signed testing release from this incomplete checkpoint. Actual S20 validation remains Gate E.
