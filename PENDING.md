# IPAEngine fork — current handoff

**Status (2026-12-27):** Experimental v0.2.1 implementation remains in [draft PR #2](https://github.com/wenli767/IpaEngine/pull/2), not merged or device-tested. Source commit `e1de7e3a1a1fb261307d18e6f0771c077af8f268` passed the [Experimental APK run #52079405874](https://github.com/wenli767/IpaEngine/actions/runs/52079405874): Go and bounded-trace Java tests passed, Android APK compiled, package/version/signature verified, and [test artifact IpaEngine-TEST-491ffed](https://github.com/wenli767/IpaEngine/actions/runs/52079405874/artifacts/17963772119) uploaded (38.6 MB ZIP). **No official release, merge or S20 install/test yet.** Existing IPAEngine was not modified.

## Next action

**Next: owner S20 installation and functional tests.** Download the ZIP artifact from [run #52079405874](https://github.com/wenli767/IpaEngine/actions/runs/52079405874/artifacts/17963772119), extract the APK, confirm it installs **alongside** the existing app as `dev.wenli767.ipaengine.experimental`, then import Frenzy into its separate iOS environment. Test services one at a time with iOS restart, capture/export/clear diagnostics, and compare against the all-off baseline; record actual results in [Frenzy investigation](docs/frenzy-compatibility-notes.md). Do not claim a Frenzy fix without those results. **Blocker for repeatable updates:** set a private stable test keystore using the workflow's `TEST_KEYSTORE_*` secrets and use a trusted manual run before investing data in test builds; current PR artifact uses a disposable debug key that cannot reliably upgrade later builds.

## Current scope

- **Target:** Galaxy S20 (Snapdragon 865), Frenzy v1.117.0.
- **Planned v0.2.1:** reversible controls for five experimental iOS services and bounded, shareable per-app diagnostic logging, both disabled by default.
- **Known behavior:** IPAEngine v0.2.0 shows Frenzy's intro but Continue does not advance. A separate full iDroid run reached SMS verification; it is not a controlled same-device comparison.
- **Test safety:** Check the existing installation's signing certificate, fork update endpoint, and package identity **before** test APK installation. Never uninstall an existing IPAEngine or discard its iOS root merely to try a debug build.
- **Source of details:** [Frenzy investigation](docs/frenzy-compatibility-notes.md), [implementation plan](docs/v0.2.1-implementation-plan.md), [Technical Review](docs/v0.2.1-technical-review.md), [build/overlay guide](docs/overlay.md).

## Completion handoff rule

When a milestone actually changes, update this file with the exact checked commit, real build/device evidence, unresolved blockers, and **one next role/action**. Use Git history for completed tasks and avoid a parallel activity log. This file records state; it is not approval to release or contact upstream.
