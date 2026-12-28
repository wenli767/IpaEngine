# IPAEngine fork charter

**Project:** [wenli767/IpaEngine](https://github.com/wenli767/IpaEngine), derived from [Ma7moud3ly/IpaEngine](https://github.com/Ma7moud3ly/IpaEngine), which itself builds on [tiann/iDroid](https://github.com/tiann/iDroid).

## Purpose

Improve IPAEngine's compatibility and efficiency for running iOS applications on Android, beginning with **Frenzy – friends only** on the **Samsung Galaxy S20 (Snapdragon 865, Android 13)**. The original v0.2.0 Continue-screen failure and separate iDroid SMS-screen comparison are **historical investigation context**; the owner later reached a signed-in Frenzy session using an experimental keyboard workaround. The current v0.3.12 investigation concerns severe **Tiny You** gameplay slowdown and an opt-in JIT branch-patching experiment that has not activated on-device. Neither the suspected WebKit maximum-protection path nor a performance improvement has been confirmed on the S20.

The longer-term aim is a generally useful, lightweight IPAEngine fork, not a hard-coded Frenzy-only application. Share validated, reusable fixes with the upstream maintainer when separately authorized.

## Governing principles

- **Compatibility before optimization.** First establish what Frenzy requires, then retain only the necessary services and fixes. Do not equate fewer enabled services, less storage, or a successful boot with functional compatibility.
- **Preserve the lightweight baseline.** Keep IPAEngine's app-mode design, lazy file retrieval and on-demand service startup. Experimental options and detailed logging are disabled by default.
- **Evidence-driven troubleshooting.** Treat service, Core ML, IOSurface and network errors as leads until a controlled test establishes their role. Record device, app build, enabled profile, logs and actual outcome. A working iDroid run on another device does not isolate a missing IPAEngine service.
- **Safe experimentation.** Preserve installed firmware, imported apps, and app data. Use reversible service profiles, reliable recovery/reset, bounded logs and a compatible signing/update strategy before installing test APKs.
- **Small, upstream-friendly changes.** Keep the existing iDroid pin during the narrow active experiment; change the pin only after a separate compatibility/prebuilt review. Use small IPAEngine overlays, follow `overlay.lock` and the existing build workflow, and avoid unrelated frameworks or broad emulation changes.
- **Privacy and honest release status.** Never commit raw traces containing personal identifiers, phone numbers, codes or credentials. A completed APK build does not establish Frenzy compatibility or performance. Label experimental builds accurately and verify the actual downloadable build before announcing a release.

## Current milestone and authority

The latest device-tested experiment is **v0.3.13**, on [`work/v0.3.13-jit-max-protection`](https://github.com/wenli767/IpaEngine/tree/work/v0.3.13-jit-max-protection). The Dec 28 S20 recording verified JIT RX/RW protection activation and at least 32,768 branch patches; lower PAuth and kernel CPU rates were measured, but **visible gameplay smoothness and causation remain unverified**. The previous v0.3.12 evidence is preserved on [`work/v0.3.12-jit-lifecycle`](https://github.com/wenli767/IpaEngine/tree/work/v0.3.12-jit-lifecycle). `main` retains its historical source baseline, not these experimental changes.

- [Active experimental work, verification status and one next action](https://github.com/wenli767/IpaEngine/blob/work/v0.3.13-jit-max-protection/PENDING.md)
- [Last device-verified v0.3.12 evidence and reviewed design](https://github.com/wenli767/IpaEngine/blob/work/v0.3.12-jit-lifecycle/PENDING.md)
- [v0.3.12 JIT lifecycle investigation](https://github.com/wenli767/IpaEngine/blob/work/v0.3.12-jit-lifecycle/docs/v0.3.12-jit-lifecycle.md)
- [Performance logging and Share logs](https://github.com/wenli767/IpaEngine/blob/work/v0.3.12-jit-lifecycle/docs/logging.md)
- [Recorded Frenzy findings](docs/frenzy-compatibility-notes.md)
- Existing [README](README.md), [build details](docs/overlay.md), and [source structure](docs/structure.md) remain references for the upstream-derived baseline.

**Historical planning:** v0.2.1 proposed reversible candidate-service controls and bounded diagnostics; its [implementation plan](docs/v0.2.1-implementation-plan.md) and [technical review](docs/v0.2.1-technical-review.md) are retained for history, **not** the current implementation handoff.

The owner's current instructions supersede earlier project plans. Altering this charter's objectives or publishing/contributing externally requires the owner's explicit direction.
