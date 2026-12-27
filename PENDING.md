# IPAEngine fork — current handoff

**Status (2026-12-27):** Experimental v0.2.2 diagnostic changes are implemented in [draft PR #3](https://github.com/wenli767/IpaEngine/pull/3), stacked on [v0.2.1 PR #2](https://github.com/wenli767/IpaEngine/pull/2). GitHub Actions [run #52083672843](https://github.com/wenli767/IpaEngine/actions/runs/52083672843) **passed** Go/JVM tests, the bounded host touch marker/ZIP stress test, Android compilation, and the package/version/signing checks. [APK ZIP artifact IpaEngine-TEST-6424ace](https://github.com/wenli767/IpaEngine/actions/runs/52083672843/artifacts/17965013779) is version `0.2.2-test.6424ace`, `versionCode=100010`, package `dev.wenli767.ipaengine.experimental`, and signing certificate SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. The owner-configured single secret `TEST_SIGNING_BUNDLE` was independently verified in [signing check #52083286337](https://github.com/wenli767/IpaEngine/actions/runs/52083286337). Source commit built: `6424ace392167bf3dd877f9e09c3405dd7ef6ae0`. **No official release, tag, or merge.** A December 27 private diagnostic ZIP independently confirms v0.2.2 was installed and produced working bounded diagnostics on the S20. It does **not** establish a Frenzy fix or explain how the previous installation was replaced.

## Next action

**Next: establish guest input reception and scene response after the Continue tap.** [The December 27 v0.2.2 trace analysis](docs/frenzy-compatibility-notes.md#v022-actual-galaxy-s20-trace-december-27-2026) confirms 14 Android touch down/up pairs (02:59:53–03:00:09), all five experimental services off, a living `AppProduction` process through those taps, and a later normal exit preceding `StopRuntime → Kernel.restart`. There is **no guest digitizer or Frenzy handler acknowledgment** and no confirmed application crash. UI outcome for this v0.2.2 test was not independently stated. Narrowly trace that first unobserved boundary; avoid speculative compatibility changes.

**Signing continuity:** The v0.2.2 package is now verified **installed and running**, despite the previous signing incompatibility. The logs do not show whether the original `0.2.1` data was preserved, so do not claim an in-place upgrade. The v0.2.1 disposable signing key remains unavailable; subsequent permanently signed builds are mutually update-compatible with increasing `versionCode`. **Do not recommend uninstalling or discarding existing iOS data without explicit owner authorization.**

## Scope and evidence

- Target: Galaxy S20, Snapdragon 865, Android 13; Frenzy v1.117.0 (`AppProduction`), pinned iDroid v0.11.0.
- v0.2.1 ZIP (December 27): five services requested/registered, no confirmed app crash, `NSURLErrorDomain -1004` and `LaunchPlaceholderViewController` warnings. Neither warning established a root cause or tap correlation.
- v0.2.2 features **verified on-device:** bounded `experimental/host-touch-events.txt` exported with a 25.3 MB untruncated trace and accurate service profile. No guest touch receipt, Frenzy Continue handler, onscreen result, or Frenzy fix established.
- See [Frenzy observations](docs/frenzy-compatibility-notes.md), [v0.2.2 implementation plan](docs/v0.2.2-implementation-plan.md) and [signing rules](docs/experimental-apk-signing.md).
- Do not commit private logs, IPA, tokens, passwords or signing keys; do not tag or publish a release.

## Completion handoff

Record exact user/device verification, source commit and artifact, any failing boundary, and **one** next step here. Use Git history for finished work instead of a duplicate activity log.
