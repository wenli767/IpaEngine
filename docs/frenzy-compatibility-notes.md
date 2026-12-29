# Frenzy compatibility investigation (IpaEngine and iDroid)

**Recorded:** 2026-12-24; **upstream resolution checked:** 2026-12-29. **Status:** Official IpaEngine v0.3.0 reports the Frenzy **Continue** blocker fixed by restoring media-file support. Full Frenzy sign-in/end-to-end function on the S20 remains unverified here.

This is a troubleshooting record from hands-on tests, not a claim that the listed problems have been fixed in this repository. Separate **observations**, **upstream fixes**, and **possible causes** below.

## Test environment

- **iOS app:** Frenzy – friends only, version **1.117.0** (decrypted IPA).
- **Bundle ID:** `com.fireapps.marquis.YapExperience`.
- **Observed guest application process:** `AppProduction`.
- **IpaEngine host:** Samsung Galaxy S20, Snapdragon 865, Android 13.
- **IpaEngine builds tested:** **v0.1.0** and the official upstream **v0.2.0** release.
- **Comparison:** Full **iDroid** was subsequently run on Android with the same app. The exact device and installed iDroid build were not independently reconfirmed for that test.

**Repository state:** This fork originally pointed to commit `858da02a13c46376c589b3934aad77fd77b29bd2`, which predated upstream v0.2.0. On 2026-12-24, the official **v0.2.0 source** was merged into the fork, preserving this troubleshooting document. That brings in the upstream `F_PREALLOCATE` implementation; it does **not** mean Frenzy now works end-to-end.

## Outcomes by runtime

| Runtime | Observed result | Interpretation |
| --- | --- | --- |
| **IpaEngine v0.1.0** | Frenzy launched and FrontBoard reported scene content state 2, but the visible app area stayed blank/white. | Launch progressed; UI never rendered usefully. |
| **IpaEngine v0.2.0 (upstream release)** | Frenzy displayed its introductory **Flash Warning / Tap to Continue** screen. Tapping registered (haptic feedback) but did not advance. | Major improvement over the white screen, **not** a functioning app. No application crash was confirmed. |
| **Full iDroid** | Frenzy launched, accepted a phone number, and advanced to an SMS verification-code screen; **Resend Code** was available. No code was confirmed received at the time of testing. | iDroid got farther through the app flow than IpaEngine. Account creation/login was **not** established. |

In the iDroid test, Safari successfully loaded `https://example.com`, establishing **general outbound networking**. That does not prove that Frenzy's verification request reached its backend. A missing SMS may have been filtered as spam, but this was **not confirmed**.

## v0.1.0: reproducible preallocation failure

Targeted guest syscall tracing captured four failures of Darwin `fcntl` command **`0x2a` / 42 (`F_PREALLOCATE`)**, each returning **`EINVAL` (errno 22)**:

```text
fcntl(0x35, 0x2a, ...) = errno 0x16
fcntl(0x36, 0x2a, ...) = errno 0x16
fcntl(0x39, 0x2a, ...) = errno 0x16
fcntl(0x2c, 0x2a, ...) = errno 0x16
```

Core ML/BNNS also reported **`BNNS Graph Compile: failed to preallocate file with error: Invalid argument`**. Examination of the v0.1.0 `kernel/bsd.cpp` implementation showed no guest `F_PREALLOCATE` handler.

- **Confirmed:** The syscall was unsupported and the failure reproducible.
- **Not established:** Whether that failure alone caused the white screen.

The upstream maintainer addressed `F_PREALLOCATE` (and StoreKit request handling) in **IpaEngine v0.2.0**, merged via [upstream PR #2](https://github.com/Ma7moud3ly/IpaEngine/pull/2), and said it should address [Frenzy issue #1](https://github.com/Ma7moud3ly/IpaEngine/issues/1). On the user's v0.2.0 test, the original preallocation errors were no longer present and the introductory UI became visible, but the app remained blocked at Continue.

## v0.2.0: remaining observations, not proven causes

Targeted `AppProduction` logs contained some combination of:

- **Core ML / Apple Neural Engine** errors, including unavailable `com.apple.appleneuralengine` services.
- **`IOSurfaceSharedEvent`** failures.
- Failed connections involving **`com.apple.usernotifications.listener`** and preferences/`cfprefsd`.
- Intermittent DNS/network failures for some Firebase-related endpoints.

There was evidence of successful network asset downloads as well. These messages are **diagnostic leads**, not a verified explanation for the stuck button.

The IpaEngine app-mode environment is deliberately smaller than full iDroid: [`docs/ipa-board.md`](ipa-board.md) documents the lack of an iOS Home Screen and notifications, and [`overlay/tools/fwprep/board.go`](../overlay/tools/fwprep/board.go) limits launched services. Its comments list `com.apple.usernotificationsd` among excluded services while `com.apple.cfprefsd.xpc.daemon` is retained. A `cfprefsd` connection error **does not by itself prove** the daemon was excluded. It is plausible that missing services or incompatible graphical/ML facilities matter to Frenzy, but no root cause has been isolated.

## v0.3.0 upstream resolution: media parser dependency

**Source-verified upstream change, not a controlled S20 test:** In official IpaEngine **v0.2.0**, the app-mode `ipaBoardJobs` allowlist included `com.apple.mediaplaybackd` and `com.apple.videocodecd` but **omitted `com.apple.mediaparserd`**. Official **v0.3.0** adds exactly this entry:

```go
"com.apple.mediaparserd": true, // video and sound files, for mediaplaybackd
```

The [official v0.3.0 release notes](https://github.com/Ma7moud3ly/IpaEngine/blob/v0.3.0/docs/releases/v0.3.0.md) explicitly state that video/sound files packaged inside apps now play and identify missing media playback as why Frenzy's **Continue** button failed. Compare the [v0.2.0 allowlist](https://github.com/Ma7moud3ly/IpaEngine/blob/v0.2.0/overlay/tools/fwprep/board.go) with [v0.3.0](https://github.com/Ma7moud3ly/IpaEngine/blob/v0.3.0/overlay/tools/fwprep/board.go). This is the upstream-supported explanation for the earlier blocked transition, **not** proof that all Frenzy features or authentication now work on the owner's device.

**Investigation lesson:** The v0.2.1 experimental-service shortlist (notifications, PluginKit, network helper, system events, accounts) [missed `mediaparserd`](v0.2.1-implementation-plan.md). The earlier Core ML, IOSurface, notifications and DNS warnings were plausible leads but did not establish the blocking dependency. For future compatibility/performance investigations, identify the **specific operation unable to progress**, trace its producer/consumer or daemon dependency chain, and compare actual enabled services/source with a working reference before proposing or testing fixes. Do not treat visible log errors alone as causal proof. This media-service finding does **not** explain later game lag, audio glitches or slow loading.

## Obtaining detailed logs

Ordinary **Share Logs** was insufficient for troubleshooting some early app startup events. During the investigation:

1. Wireless **ADB** from **Termux** was used to place guest kernel logging arguments in IpaEngine's private `files/ikernel.args`.
2. Tracing was narrowed to the guest process `AppProduction` (notably `--log trap --only AppProduction`), and iOS was stopped/restarted for the arguments to take effect.
3. The issue was reproduced and logs exported using **Share Logs**.
4. Earlier unrestricted tracing generated approximately **484 MB**, while an exported bundle was approximately **16 MB** and omitted relevant earlier events. Those sizes are observations from this debugging session, **not** fixed IpaEngine limits.

A command recorded during the chat for configuring an expanded targeted trace was:

```sh
printf '%s\n' '--log' 'trap' '--only' 'AppProduction,YapExperience' '--guest-env' 'OS_ACTIVITY_DT_MODE=1' | adb shell run-as ma7moud3ly.ipaengine tee files/ikernel.args
```

**Caveat:** This is a historical command captured in the conversation, not a newly verified command for every release. The narrower `--log trap --only AppProduction` configuration is the trace most directly associated with the original `F_PREALLOCATE` finding. Confirm available flags, package name, and file handling against the installed build before reuse.

**Requested improvement:** An optional **Detailed Logging** toggle in IpaEngine Settings, with per-app filtering, bounded output, and useful **Share Logs** export, so diagnosing compatibility problems does not require ADB.

## Open questions / next checks

1. **Frenzy under IpaEngine:** The upstream v0.3.0 media parser fix explains the v0.2.0 Continue blocker. If further compatibility verification is needed, record the exact installed build, S20 behavior beyond Continue and any sign-in failure separately; do not re-open the original daemon hypotheses without new contrary evidence.
2. **Frenzy under iDroid:** Check Android Messages' **Spam & blocked** for the verification SMS, then retry within reasonable rate limits. Merely reaching the code-entry screen (or tapping Resend Code) does not establish that the verification request was accepted by Frenzy's server. iDroid need not receive SMS itself; the number's actual Android phone can receive the code.
3. **Evidence for upstream:** The original Continue failure is reported fixed upstream in v0.3.0. Report only a **reproduced residual issue**, with the exact build and redacted evidence, rather than opening another issue for the already addressed blocker.
4. **Source synchronization:** The recorded merge of upstream **v0.2.0** into this fork is historical; the v0.3.0 fix above was verified in **upstream source**, not by this document's S20 runtime tests or by assuming the fork's current branch contains it.

## References

- [IpaEngine upstream issue #1 — Frenzy white screen and F_PREALLOCATE](https://github.com/Ma7moud3ly/IpaEngine/issues/1) (includes the maintainer's reply).
- [IpaEngine upstream PR #2 — v0.2.0](https://github.com/Ma7moud3ly/IpaEngine/pull/2).
- [IpaEngine v0.2.0 release](https://github.com/Ma7moud3ly/IpaEngine/releases/tag/v0.2.0).
- [iDroid upstream](https://github.com/tiann/iDroid).
- [IpaEngine app-mode/service design](ipa-board.md) and [repository structure](structure.md).

**Privacy:** Before publicly posting log archives or recordings, remove phone numbers, verification codes, account identifiers, credentials, tokens, and any other sensitive content.
