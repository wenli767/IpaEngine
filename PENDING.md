# IPAEngine fork — current handoff

**Status (2026-12-27):** Experimental v0.2.1 implementation is proposed on [PR #2](https://github.com/wenli767/IpaEngine/pull/2), not merged or device-tested. The existing IPAEngine v0.2.0 installation remains untouched. GitHub Actions automated tests and APK verification determine whether the candidate is testable; **no official release is planned**. Stable upgrade signing requires the owner's private `TEST_KEYSTORE_*` GitHub Actions secrets, not stored in Git.

## Next action

**Next: validate PR #2 and test on the S20.** Check the latest [Experimental APK workflow](https://github.com/wenli767/IpaEngine/actions/workflows/build.yml) for a passing Go/Java test job and APK build, inspect the artifact's package ID, fingerprint and test version, and download/install the side-by-side `dev.wenli767.ipaengine.experimental` APK without touching upstream. If CI fails, repair only the failing code and rerun. Then perform the plan's S20 service-by-service and ZIP export checks, recording what is actually observed in [Frenzy investigation](docs/frenzy-compatibility-notes.md). Do not merge or tag on presumed success. Repeatable in-place upgrades require an owner-configured stable test keystore; disposable PR signing is valid for a fresh test only.

## Current scope

- **Target:** Galaxy S20 (Snapdragon 865), Frenzy v1.117.0.
- **Planned v0.2.1:** reversible controls for five experimental iOS services and bounded, shareable per-app diagnostic logging, both disabled by default.
- **Known behavior:** IPAEngine v0.2.0 shows Frenzy's intro but Continue does not advance. A separate full iDroid run reached SMS verification; it is not a controlled same-device comparison.
- **Test safety:** Check the existing installation's signing certificate, fork update endpoint, and package identity **before** test APK installation. Never uninstall an existing IPAEngine or discard its iOS root merely to try a debug build.
- **Source of details:** [Frenzy investigation](docs/frenzy-compatibility-notes.md), [implementation plan](docs/v0.2.1-implementation-plan.md), [Technical Review](docs/v0.2.1-technical-review.md), [build/overlay guide](docs/overlay.md).

## Completion handoff rule

When a milestone actually changes, update this file with the exact checked commit, real build/device evidence, unresolved blockers, and **one next role/action**. Use Git history for completed tasks and avoid a parallel activity log. This file records state; it is not approval to release or contact upstream.
