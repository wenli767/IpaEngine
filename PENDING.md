# IPAEngine fork — current handoff

**Status (2026-12-27):** Documentation and technical review only. **v0.2.1 is not implemented or released.** The fork's v0.2.0 source baseline was merged at `5bf7c48c53803c3a44c30a68040a364d55e5d90e`. No v0.2.1 application changes or S20 verification are established.

## Next action

**Plan revision (implementer or owner-authorized agent):** Resolve the four **Major / Open** findings in [v0.2.1 Technical Review](docs/v0.2.1-technical-review.md) with one integrated update of the [v0.2.1 implementation plan](docs/v0.2.1-implementation-plan.md), without expanding the agreed feature scope. Then implement on a working branch and verify source, APK and actual S20 behavior before release. Do not mark issues resolved based on source review alone.

## Current scope

- **Target:** Galaxy S20 (Snapdragon 865), Frenzy v1.117.0.
- **Planned v0.2.1:** reversible controls for five experimental iOS services and bounded, shareable per-app diagnostic logging, both disabled by default.
- **Known behavior:** IPAEngine v0.2.0 shows Frenzy's intro but Continue does not advance. A separate full iDroid run reached SMS verification; it is not a controlled same-device comparison.
- **Test safety:** Check the existing installation's signing certificate, fork update endpoint, and package identity **before** test APK installation. Never uninstall an existing IPAEngine or discard its iOS root merely to try a debug build.
- **Source of details:** [Frenzy investigation](docs/frenzy-compatibility-notes.md), [implementation plan](docs/v0.2.1-implementation-plan.md), [Technical Review](docs/v0.2.1-technical-review.md), [build/overlay guide](docs/overlay.md).

## Completion handoff rule

When a milestone actually changes, update this file with the exact checked commit, real build/device evidence, unresolved blockers, and **one next role/action**. Use Git history for completed tasks and avoid a parallel activity log. This file records state; it is not approval to release or contact upstream.
