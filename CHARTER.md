# IPAEngine fork charter

**Project:** [wenli767/IpaEngine](https://github.com/wenli767/IpaEngine), derived from [Ma7moud3ly/IpaEngine](https://github.com/Ma7moud3ly/IpaEngine), which itself builds on [tiann/iDroid](https://github.com/tiann/iDroid).

## Purpose

Improve IPAEngine's compatibility and efficiency for running iOS applications on Android, beginning with **Frenzy – friends only** on the **Samsung Galaxy S20 (Snapdragon 865, Android 13)**. The immediate goal is to determine why IPAEngine v0.2.0 stops at Frenzy's Continue screen even though full iDroid reaches the SMS verification screen in a separate device test.

The longer-term aim is a generally useful, lightweight IPAEngine fork, not a hard-coded Frenzy-only application. Share validated, reusable fixes with the upstream maintainer when separately authorized.

## Governing principles

- **Compatibility before optimization.** First establish what Frenzy requires, then retain only the necessary services and fixes. Do not equate fewer enabled services, less storage, or a successful boot with functional compatibility.
- **Preserve the lightweight baseline.** Keep IPAEngine's app-mode design, lazy file retrieval and on-demand service startup. Experimental options and detailed logging are disabled by default.
- **Evidence-driven troubleshooting.** Treat service, Core ML, IOSurface and network errors as leads until a controlled test establishes their role. Record device, app build, enabled profile, logs and actual outcome. A working iDroid run on another device does not isolate a missing IPAEngine service.
- **Safe experimentation.** Preserve installed firmware, imported apps, and app data. Use reversible service profiles, reliable recovery/reset, bounded logs and a compatible signing/update strategy before installing test APKs.
- **Small, upstream-friendly changes.** Keep iDroid's submodule pinned during v0.2.1; use small IPAEngine overlays, follow `overlay.lock` and existing build workflow, avoid adding unrelated frameworks or broad emulation changes.
- **Privacy and honest release status.** Never commit raw traces containing personal identifiers, phone numbers, codes or credentials. A completed APK build does not establish Frenzy compatibility or performance. Label experimental builds accurately and verify the actual downloadable build before announcing a release.

## Current milestone and authority

**v0.2.1** is an **experimental services and diagnostics** milestone: Settings controls for a small candidate-service allowlist; configurable, low-overhead, bounded diagnostic capture and ZIP export without ADB; and repeatable S20 testing. **It is not a committed Frenzy fix.**

- [Current v0.2.1 implementation plan](docs/v0.2.1-implementation-plan.md)
- [Technical review of that plan](docs/v0.2.1-technical-review.md)
- [Recorded Frenzy findings](docs/frenzy-compatibility-notes.md)
- [Current next action](PENDING.md)
- Existing [README](README.md), [build details](docs/overlay.md), and [source structure](docs/structure.md) remain authoritative for how upstream IPAEngine works.

The owner's current instructions supersede earlier project plans. Altering this charter's objectives or publishing/contributing externally requires the owner's explicit direction.
