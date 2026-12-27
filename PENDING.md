# IPAEngine fork — current handoff

**Status (Dec 27, 2026):** The **exact official upstream v0.3.0 source** is mirrored in [`upstream/v0.3.0`](https://github.com/wenli767/IpaEngine/tree/upstream/v0.3.0) and [draft PR #5](https://github.com/wenli767/IpaEngine/pull/5), **not merged or rebuilt**. The owner confirms official v0.3 moves Frenzy past Continue to the **phone number field, where its keyboard disappears**. A fresh private official v0.3 recording captured at 11:37–11:38 CST on the Galaxy S20 has now been read. The [redacted diagnostic findings](docs/frenzy-compatibility-notes.md#official-v030--private-dec-27-1138-keyboard-recording-reviewed) are verified from the actual ZIP; it is **not** in Git.

The original [v0.2.4 Dynamic Service Manager implementation plan](docs/v0.2.4-implementation-plan.md) is retained, **deferred** while the new keyboard blockage is diagnosed. Older experimental PRs #2–#4 remain unchanged and separated from upstream. Do **not** uninstall or switch signing packages/data just to investigate this.

## One next action

**Determine InputUI keyboard-scene/process lifetime with a focused, non-destructive diagnostic that does not omit its middle.** In the official v0.3 ZIP, `ipa-board` successfully initializes KeyboardArbiter, assigns key focus to `AppProduction` PID 45, and the guest trace shows `KeyboardManagement.hosted` and `InputUI.keyboard` KeyboardInputScene messages. Host Android `MainActivity` holds focus until the owner leaves the app at 11:38:28. No confirmed app crash or keyboard asset prefetch failure: earlier `store.log` reported **23 keyboard ranges, 0 failed**.

**Observability blocker:** The official per-app recorder traces **only AppProduction/YapExperience**, not the **InputUI** process; raw `ikernel.log` exceeded 71 MiB, and the exported ZIP explicitly omitted **21,032,705 bytes** between its head and tail. Thus the moment of keyboard dismissal may be missing. A lone `XPC connection invalidated` at 11:38:15 is unattributed and not proof of InputUI failure. The user's keyboard disappearance is observed, but whether InputUI exits, loses focus/scene or receives an app-requested dismissal is **not established**.

**Next implementation decision:** Avoid repeating the same 70 MB app-only trace or toggling unrelated iOS services. Audit pinned upstream v0.3's `ipa-board` focus/KeyboardArbiter and per-app `RecordLog` hooks to choose one **bounded process/keyboard-scene trace** that captures InputUI launch/exit and app focus without raw phone numbers, a large syscall flood or a missing middle. If a new APK is necessary, first preserve the official install/data and verify package ID/signing compatibility; a fork APK cannot be assumed to overwrite upstream. Any fix needs a controlled device test before claiming success.

## Design and limits

- `ipa-board` only writes small, capped (32 KiB) scene/client/foreground event markers when host detailed capture creates an opt-in flag. The summary correlates those with host touch timestamps, guest process/service timeline, known `NSURLErrorDomain` codes, and UIKit appearance warnings. It excludes raw URL/host/account information and is embedded in the existing bounded ZIP.
- FrontBoard scene events **cannot prove or disprove navigation within a UIKit/SwiftUI screen**. Service lookups **cannot establish HTTP request starts/completions/success**, and raw printed warnings have only approximate log-order timestamps with unknown request attribution. The timeline labels these unobservable boundaries; no network interceptor, TLS bypass, speculative services or GPU fix was introduced.
- Signing continuity: v0.2.2 and v0.2.3 share the pinned permanent certificate with increasing `versionCode`; Android updating without data loss is **not yet device-verified** for v0.2.3. Historical v0.2.1 used an incompatible disposable key and cannot update to the new signer.
- See [v0.2.3 plan](docs/v0.2.3-implementation-plan.md), [audit](docs/v0.2.3-evidence-audit.md), [Frenzy findings](docs/frenzy-compatibility-notes.md) and [one-secret signing procedure](docs/experimental-apk-signing.md).
- Raw logs, decrypted IPAs, credentials, account details and signing keys must not enter Git; leave all PRs in draft pending owner approval.

## Completion rule

After the **single new device trial**, record the exact APK, observed Continue outcome, categorized post-tap evidence, any verified regression and **one** next discriminating test or smallest supported fix. Avoid repetitive service sweeps and broad speculative changes.
