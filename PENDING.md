# IPAEngine fork — current handoff

**Status (2026-12-27):** Experimental v0.2.2 diagnostic changes are implemented in [draft PR #3](https://github.com/wenli767/IpaEngine/pull/3), stacked on [v0.2.1 PR #2](https://github.com/wenli767/IpaEngine/pull/2). GitHub Actions [run #52083672843](https://github.com/wenli767/IpaEngine/actions/runs/52083672843) **passed** Go/JVM tests, the bounded host touch marker/ZIP stress test, Android compilation, and the package/version/signing checks. [APK ZIP artifact IpaEngine-TEST-6424ace](https://github.com/wenli767/IpaEngine/actions/runs/52083672843/artifacts/17965013779) is version `0.2.2-test.6424ace`, `versionCode=100010`, package `dev.wenli767.ipaengine.experimental`, and signing certificate SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. The owner-configured single secret `TEST_SIGNING_BUNDLE` was independently verified in [signing check #52083286337](https://github.com/wenli767/IpaEngine/actions/runs/52083286337). Source commit built: `6424ace392167bf3dd877f9e09c3405dd7ef6ae0`. **No official release, tag, merge, S20 v0.2.2 installation, or Frenzy fix was demonstrated.**

## Next action

**Preserve the existing S20 installation and establish the next discriminating observation.** The owner has reported that Frenzy still stops at Continue under the installed `0.2.1-test.491ffed` APK. Using that existing installation, compare all-off and all-on service profiles, export and verify the previous trace, clear after exporting, restart and confirm new capture, and record exact tap time/outcome without needing a new APK. [v0.2.2 plan](docs/v0.2.2-implementation-plan.md) specifies the trace procedure and stopping criteria.

**Device-test blocker:** The previous installed v0.2.1 APK used a disposable key that was lost when the temporary CI runner ended. The new permanent key cannot update that installed APK in place. The owner has declined a migration/reinstall or another iOS download. **Do not recommend uninstalling, deleting, migrating or replacing the existing installation without new explicit authorization.** The v0.2.2 ZIP remains a verified *build* artifact but cannot be claimed installable as an in-place update to this particular installation. Future builds signed with the new key are mutually update-compatible when version codes increase.

## Scope and evidence

- Target: Galaxy S20, Snapdragon 865, Android 13; Frenzy v1.117.0 (`AppProduction`), pinned iDroid v0.11.0.
- v0.2.1 ZIP (December 27): five services requested/registered, no confirmed app crash, `NSURLErrorDomain -1004` and `LaunchPlaceholderViewController` warnings. Neither warning established a root cause or tap correlation.
- v0.2.2 changes: bounded `experimental/host-touch-events.txt` with monotonic host forwarding attempt markers, explicit *guest receipt unobserved* labels, launchd start/exit events in logcat, accurate blocked-capture status, exported ZIP preservation, and focused stress tests. **Device functionality is untested.**
- See [Frenzy observations](docs/frenzy-compatibility-notes.md), [v0.2.2 implementation plan](docs/v0.2.2-implementation-plan.md) and [signing rules](docs/experimental-apk-signing.md).
- Do not commit private logs, IPA, tokens, passwords or signing keys; do not tag or publish a release.

## Completion handoff

Record exact user/device verification, source commit and artifact, any failing boundary, and **one** next step here. Use Git history for finished work instead of a duplicate activity log.
