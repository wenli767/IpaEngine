# IPAEngine fork — current handoff

**Status (2026-12-27):** The v0.2.3 diagnostic implementation is committed in [draft PR #4](https://github.com/wenli767/IpaEngine/pull/4), stacked on [v0.2.2 PR #3](https://github.com/wenli767/IpaEngine/pull/3) and [v0.2.1 PR #2](https://github.com/wenli767/IpaEngine/pull/2). [Signed APK run #52087286892](https://github.com/wenli767/IpaEngine/actions/runs/52087286892) **passed** existing Go/JVM tests, the 120 MiB bounded trace/export stress test, the new post-tap two-lane privacy/attribution/ZIP test, Android native/Java APK compilation and certificate verification. [APK artifact IpaEngine-TEST-4a7239e](https://github.com/wenli767/IpaEngine/actions/runs/52087286892/artifacts/17967292569), source commit `4a7239e805bc10bdc0479da7e73afa0de7ca5df7`, package `dev.wenli767.ipaengine.experimental`, version `0.2.3-test.4a7239e`, versionCode `100012`, signer SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` (same certificate as v0.2.2). **No official release, tag, merge, on-device v0.2.3 trial or Frenzy fix has been demonstrated.**

## One next action

**Perform one v0.2.3 post-tap capture on the S20, then analyze both lanes together.** The owner has confirmed that Frenzy 1.117.0 **visibly responds and produces haptic feedback** on Continue but never advances. Existing v0.2.2 data had all five services off, 14 paired touch events, a responsive/running `AppProduction` process, and no confirmed crash. The `-1200` TLS warning and UIKit appearance warning were *before* the first tap, with no established causal link. [Source-verified v0.2.3 evidence audit](docs/v0.2.3-evidence-audit.md).

Install the signed v0.2.3 test APK over the **already permanently signed v0.2.2** installation only if Android accepts the update in place; never uninstall, clear app data or download iOS again. Confirm the app launches with existing iOS/apps preserved. In Experimental Diagnostics: **stop iOS → export old ZIP → clear prior frozen capture → enable Detailed Logging, target `AppProduction` → restart iOS → confirm recording → launch Frenzy → tap Continue once → allow a brief interval → stop iOS → export private ZIP**. Confirm the ZIP contains `experimental/post-tap-timeline.txt` with aligned `presentation` and `network` events and their explicit visibility/attribution limits. Analyze for a correlated observed defect; do not infer a missing in-app handler or request from silence.

## Design and limits

- `ipa-board` only writes small, capped (32 KiB) scene/client/foreground event markers when host detailed capture creates an opt-in flag. The summary correlates those with host touch timestamps, guest process/service timeline, known `NSURLErrorDomain` codes, and UIKit appearance warnings. It excludes raw URL/host/account information and is embedded in the existing bounded ZIP.
- FrontBoard scene events **cannot prove or disprove navigation within a UIKit/SwiftUI screen**. Service lookups **cannot establish HTTP request starts/completions/success**, and raw printed warnings have only approximate log-order timestamps with unknown request attribution. The timeline labels these unobservable boundaries; no network interceptor, TLS bypass, speculative services or GPU fix was introduced.
- Signing continuity: v0.2.2 and v0.2.3 share the pinned permanent certificate with increasing `versionCode`; Android updating without data loss is **not yet device-verified** for v0.2.3. Historical v0.2.1 used an incompatible disposable key and cannot update to the new signer.
- See [v0.2.3 plan](docs/v0.2.3-implementation-plan.md), [audit](docs/v0.2.3-evidence-audit.md), [Frenzy findings](docs/frenzy-compatibility-notes.md) and [one-secret signing procedure](docs/experimental-apk-signing.md).
- Raw logs, decrypted IPAs, credentials, account details and signing keys must not enter Git; leave all PRs in draft pending owner approval.

## Completion rule

After the **single new device trial**, record the exact APK, observed Continue outcome, categorized post-tap evidence, any verified regression and **one** next discriminating test or smallest supported fix. Avoid repetitive service sweeps and broad speculative changes.
