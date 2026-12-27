# IPAEngine fork — current handoff

**Status (2026-12-27):** Experimental v0.2.1 implementation remains in [draft PR #2](https://github.com/wenli767/IpaEngine/pull/2), not merged or device-tested. Source commit `e1de7e3a1a1fb261307d18e6f0771c077af8f268` passed the [Experimental APK run #52079405874](https://github.com/wenli767/IpaEngine/actions/runs/52079405874): Go and bounded-trace Java tests passed, Android APK compiled, package/version/signature verified, and [test artifact IpaEngine-TEST-491ffed](https://github.com/wenli767/IpaEngine/actions/runs/52079405874/artifacts/17963772119) uploaded (38.6 MB ZIP). **No official release or merge.** The owner subsequently tested the experimental APK on the Galaxy S20 and reported that Frenzy still stops at the same point; device evidence is user-reported and not a confirmed cause. The upstream IPAEngine installation remains separately preserved.

## Next action

**Next: preserve the installed test environment and investigate Frenzy with the existing diagnostics.** The user reports v0.2.1 still fails at Continue. [APK signing workflow](docs/experimental-apk-signing.md) now prevents publishing fresh disposable-key artifacts; user-installable builds require only **one** GitHub Actions secret, `TEST_SIGNING_BUNDLE`, using the privately generated one-line key file. The signing certificate SHA-256 fingerprint is pinned in the workflow and has been locally verified. The secret still needs to be added by the owner in GitHub settings; no secret or key is committed to the repository. **Non-negotiable Android constraint:** the current `0.2.1-test.491ffed` APK cannot be upgraded by a new key, and its original ephemeral private signing key was not preserved in Git or the build artifact. Do not claim a workflow change can update it; do not uninstall or erase its iOS root without explicit owner authorization. No official release or tag.

## Current scope

- **Target:** Galaxy S20 (Snapdragon 865), Frenzy v1.117.0.
- **Planned v0.2.1:** reversible controls for five experimental iOS services and bounded, shareable per-app diagnostic logging, both disabled by default.
- **Known behavior:** IPAEngine v0.2.0 shows Frenzy's intro but Continue does not advance. A separate full iDroid run reached SMS verification; it is not a controlled same-device comparison.
- **Test safety:** Check the existing installation's signing certificate, fork update endpoint, and package identity **before** test APK installation. Never uninstall an existing IPAEngine or discard its iOS root merely to try a debug build.
- **Source of details:** [Frenzy investigation](docs/frenzy-compatibility-notes.md), [implementation plan](docs/v0.2.1-implementation-plan.md), [Technical Review](docs/v0.2.1-technical-review.md), [build/overlay guide](docs/overlay.md).

## Completion handoff rule

When a milestone actually changes, update this file with the exact checked commit, real build/device evidence, unresolved blockers, and **one next role/action**. Use Git history for completed tasks and avoid a parallel activity log. This file records state; it is not approval to release or contact upstream.
