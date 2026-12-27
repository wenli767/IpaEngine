# IPAEngine fork — current handoff

**Status (December 27, 2026):** Official [IpaEngine v0.3.0](https://github.com/Ma7moud3ly/IpaEngine/releases/tag/v0.3.0) was released at upstream commit `70960304e824a29070440e5e31af3fe80ae77698`. Its **exact source commit is now mirrored in this fork** as [`upstream/v0.3.0`](https://github.com/wenli767/IpaEngine/tree/upstream/v0.3.0) and proposed in [draft PR #5](https://github.com/wenli767/IpaEngine/pull/5); neither the fork's `main` nor existing experiments were overwritten. **This is not a merged or signed fork APK.** The owner reports Frenzy now **advances beyond Continue** under the official v0.3 release, but the **phone-number keyboard disappears**, blocking further progress. No new v0.3 logs have been provided and the cause is **unknown**.

The earlier experimental diagnostic builds remain in [PRs #2–#4](https://github.com/wenli767/IpaEngine/pull/4); v0.2.3 was previously tested on-device with the Continue stall. The [v0.2.4 Dynamic Service Manager plan](docs/v0.2.4-implementation-plan.md) is preserved but **deferred** until the v0.3 keyboard issue has a concrete diagnostic and the fork's experimental changes are reconciled against upstream v0.3.

## One next action

**Collect one private official-v0.3 keyboard reproduction using upstream's new built-in per-app logger.** In official v0.3's Home screen, find **Frenzy → ⋮ → Record logs → Record** (this restarts iOS), enter the phone-number field until the keyboard disappears, then return to IpaEngine and choose **Stop and share**. The resulting ZIP may include the number, file names, app output or request data; **never commit it or publish it to a GitHub issue unredacted**. Before changing code, analyze the AppProduction and InputUI/KeyboardArbiter behavior, scene/focus events, guest process exits, and lazy-store keyboard asset-fetch errors, and identify the first confirmed failure. The ZIP's presence alone will not prove focus loss or a fix.

Check the **exact installed package ID and signer** before any later fork test build: upstream official APK and `dev.wenli767.ipaengine.experimental` are separate installs, not automatically update-compatible. **Do not uninstall, clear iOS firmware or data, or claim v0.3 fixes keyboard input.** No more Continue-tap tests are needed unless behavior regresses.

## Design and limits

- `ipa-board` only writes small, capped (32 KiB) scene/client/foreground event markers when host detailed capture creates an opt-in flag. The summary correlates those with host touch timestamps, guest process/service timeline, known `NSURLErrorDomain` codes, and UIKit appearance warnings. It excludes raw URL/host/account information and is embedded in the existing bounded ZIP.
- FrontBoard scene events **cannot prove or disprove navigation within a UIKit/SwiftUI screen**. Service lookups **cannot establish HTTP request starts/completions/success**, and raw printed warnings have only approximate log-order timestamps with unknown request attribution. The timeline labels these unobservable boundaries; no network interceptor, TLS bypass, speculative services or GPU fix was introduced.
- Signing continuity: v0.2.2 and v0.2.3 share the pinned permanent certificate with increasing `versionCode`; Android updating without data loss is **not yet device-verified** for v0.2.3. Historical v0.2.1 used an incompatible disposable key and cannot update to the new signer.
- See [v0.2.3 plan](docs/v0.2.3-implementation-plan.md), [audit](docs/v0.2.3-evidence-audit.md), [Frenzy findings](docs/frenzy-compatibility-notes.md) and [one-secret signing procedure](docs/experimental-apk-signing.md).
- Raw logs, decrypted IPAs, credentials, account details and signing keys must not enter Git; leave all PRs in draft pending owner approval.

## Completion rule

After the **single new device trial**, record the exact APK, observed Continue outcome, categorized post-tap evidence, any verified regression and **one** next discriminating test or smallest supported fix. Avoid repetitive service sweeps and broad speculative changes.
