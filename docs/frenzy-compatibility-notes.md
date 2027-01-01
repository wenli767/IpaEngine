# Frenzy compatibility investigation (IpaEngine and iDroid)

**Updated 2026-12-31.** The upstream v0.3.0 media change addressed Continue. The owner reported [working Standard input on standalone v0.3.17](#s20-standard-keyboard) after ADB registration and completed downloads. Restart persistence remains open. [Current compatibility findings](investigation/compatibility.md).

This is a troubleshooting record from hands-on tests, not a claim that the listed problems have been fixed in this repository. Separate **observations**, **upstream fixes**, and **possible causes** below.

## Test environment

- **iOS app:** Frenzy – friends only, version **1.117.0** (decrypted IPA).
- **Bundle ID:** `com.fireapps.marquis.YapExperience`.
- **Observed guest application process:** `AppProduction`.
- **IpaEngine host:** Samsung Galaxy S20, Snapdragon 865, Android 13.
- **Early IpaEngine builds tested:** **v0.1.0** and the official upstream **v0.2.0** release.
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

## Later display issues

See [Open Pack clipping and viewport tests](investigation/graphics.md#open-pack-clipping), [menu-triggered game reload](investigation/loading.md#menu-reload) and [0.14 Lab startup failures](investigation/compatibility.md#014-lab) for independent later symptoms. The media service finding addresses the earlier Continue transition.

## S20 standard keyboard

**2026-12-30 · Working after iOS download (owner-reported).** With the original `com.apple.TextInput.kbd` job registered through ADB, the Standard keyboard initially stayed visible without accepting taps while iOS files were still downloading. Once those downloads finished, the owner reports the keyboard worked perfectly. Both earlier captures below predate the registration; neither includes the working session. This establishes usable typing in that configuration, **not** a controlled attribution between the restored job and download completion, nor persistence across an iOS restart.

### What previously worked

- **December 27, official v0.3.0.** Frenzy reached phone entry. The keyboard disappeared and Back went unanswered. The retained app trace included 78,413 failed lookups across 12 microphone image variants. A gap in the export obscured the onset.
- **[v0.3.1 test 76325f5](https://github.com/wenli767/IpaEngine/commit/76325f5bcc33c6de41baa171779e80742b80619b).** The owner used Standard without the number pad or speech mode, entered the number and code, then found Frenzy signed in after restarting past a stall on the final digit. The [post-login export](https://github.com/wenli767/IpaEngine/blob/00c2ab8cf1a2d8516dead33f611ed211a9972a00/docs/frenzy-compatibility-notes.md) covers the restart only. No change to Standard that explains the success was isolated. That build also omitted `kbd`.
- **December 30.** v0.3.18 removed optional keyboard controls and tracing. Installing [standalone v0.3.17](https://github.com/wenli767/IpaEngine/commit/293038654fb079bf8d907b57b849f82cea30119a) over [standalone v0.3.19](https://github.com/wenli767/IpaEngine/commit/e2beea1dd6ace7bb8e263288471114a6951cf2c1) restored them, but the keyboard still disappeared. The packaging change retained the [original v0.3.17 runtime](https://github.com/wenli767/IpaEngine/commit/a760a8b955e06f4373bdc2de2b82f065d63c705e). This install is separate from the v0.3.30 graphics recovery build.

### Evidence before restoring kbd

Galaxy S20 SM-G981U1, Snapdragon 865, Android 13. Standalone `dev.wenli767.ipaengine.standalone019`, versionCode `103242`, iDroid v0.11.0 (`4dd8a9a`), iOS 27.2.1 (24B156), app mode. Standard keyboard, keyboard tracing and performance logging on, iOS preload off. The APK SHA-256 is `380b872ceb8d7bc9457563cefd01917913f235011988dc9dd5ccd7a7ca87c274`.

| Private capture (local time) | Observed |
| --- | --- |
| 21:11, built-in keyboard trace | Frenzy received focus. Editing began, then iOS announced the keyboard would show. No completed show, hide, end-editing or InputUI exit was recorded. Back timed out. The app's main thread used 20.69 CPU seconds over 20.91 elapsed seconds. |
| 21:30, same settings with one-boot `--log time` via wireless ADB | Same sequence and Back timeout. InputUI requested `com.apple.TextInput` before editing. Frenzy requested `com.apple.inputservice.keyboardui` 55 ms after editing began and `com.apple.TextInput.preferences` at 562 ms. No `kbd` launch appeared. Main-thread usage reached about 99% of one core. |

Both runs reached at least 4,096 probes for **one** image path, `CoreGlyphsPriority.bundle/mic@3x~iphone.png`. Probing began before the next tap. The first Frenzy probe in the second run preceded its TextInput preferences lookup by about 35 ms. The [counter](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/kernel/timeline.cpp) logs thresholds, not file errors or microphone access. The service trace records first lookups per process and name, without their results. Neither capture establishes what initiated the loop.

The same address in both captures mapped on-device to `libcorecrypto.dylib + 0x2c5c`. It was a return instruction in [sampled compatibility traps](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/kernel/ipa_perf_guest.h). These samples cannot attribute total CPU time to that library. The firmware index lists a compiled asset catalog in that bundle. A missing loose PNG alone does not establish a missing icon. The [iDroid dictation retry fix](https://github.com/tiann/iDroid/commit/829e691c1a92fd319b300cb43fe4964cc09d5aa6) concerned Spotlight. No direct speech-service lookup from Frenzy was observed. [Upstream issue 10](https://github.com/Ma7moud3ly/IpaEngine/issues/10) describes similar Instagram symptoms without identifying a shared cause.

### On-device change and recovery

[Stock iDroid measurements](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/tools/measure/baseline-app.txt) show both InputUI and `kbd`. IPAEngine's [job list](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/tools/fwprep/board.go) keeps InputUI while [app-mode pruning](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/tools/fwprep/launchd.go) removes `com.apple.TextInput.kbd`. The S8 Termux helper used wireless ADB and `run-as` to check the original job's executable and both TextInput service names, back up the active cache, then add only that job on demand. It removed the job's startup triggers and verified the replacement by reading it back. The firmware's `launchd.plist.orig` was left intact. No APK, number pad or speech service change was involved.

[S8 setup and recovery](s8-wireless-adb.md) covers pairing, stale connections, package access, capture settings and the exact Termux helper.

**Separate follow-up when resumed:** An isolated [v0.3.17.1 source branch](https://github.com/wenli767/IpaEngine/tree/work/v0.3.17-kbd-auto) retains `kbd` on demand through normal app-mode job pruning and re-prunes existing roots, but is not device-verified. Verify the signed build and in-place update, then after iOS downloads finish test Standard typing **without** the ADB helper and again after a normal iOS restart. **Upstream outreach deferred:** the owner intends to inform IPAEngine's upstream maintainer later, possibly in [upstream keyboard issue #10](https://github.com/Ma7moud3ly/IpaEngine/issues/10); the similarity to Instagram has not been established. An attempted informational comment received GitHub 403, so no upstream comment was made. Do not contact upstream unless the owner authorizes it.

**Earlier-build diagnostics only (versionCode 103242).** If repeating the old ADB experiment, these commands read its registration and process state:

```sh
python ~/ipa-kbd-s20.py status
adb shell -T run-as dev.wenli767.ipaengine.standalone019 sh <<'EOF'
for p in $(ps -u "$(id -u)" -o PID=); do
  cat "/proc/$p/comm" 2>/dev/null
done | grep -xE 'AppProduction|InputUI|kbd'
EOF
```

A missing registration points to cache regeneration. A snapshot cannot distinguish a failed launch from an earlier exit or demonstrate answered requests. The S8 helper is tied to versionCode `103242`; **do not use `enable` or `undo` on a newer APK**. If a new test build fails, inspect its built-in records instead of reapplying the old helper.

**Rollback.** The local S8 helper's `python ~/ipa-kbd-s20.py undo` stops this standalone app and restores the checked backup `files/kbd-103242.bak` only if the current table still matches the one-job experiment. Save work first. If the table has changed, do not force a restore. Keep the private archives and credentials off GitHub.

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

1. **Frenzy under IpaEngine.** Standard keyboard typing now works in the owner's ADB-registered, post-download session. The remaining keyboard check is automatic `kbd` retention without ADB, including after an iOS restart. Upstream addressed Continue. [Tiny You rendering](investigation/graphics.md) and [menu reloads](investigation/loading.md#menu-reload) have separate evidence.
2. **Historical full-iDroid comparison.** Reaching SMS entry did not establish backend verification. The later fork sign-in on v0.3.1 succeeded. No outstanding SMS retry is required for this comparison.
3. **Evidence for upstream:** The original Continue failure is reported fixed upstream in v0.3.0. Report only a **reproduced residual issue**, with the exact build and redacted evidence, rather than opening another issue for the already addressed blocker.
4. **Source synchronization:** The recorded merge of upstream **v0.2.0** into this fork is historical; the v0.3.0 fix above was verified in **upstream source**, not by this document's S20 runtime tests or by assuming the fork's current branch contains it.

## References

- [IpaEngine upstream issue #1 — Frenzy white screen and F_PREALLOCATE](https://github.com/Ma7moud3ly/IpaEngine/issues/1) (includes the maintainer's reply).
- [IpaEngine upstream PR #2 — v0.2.0](https://github.com/Ma7moud3ly/IpaEngine/pull/2).
- [IpaEngine v0.2.0 release](https://github.com/Ma7moud3ly/IpaEngine/releases/tag/v0.2.0).
- [iDroid upstream](https://github.com/tiann/iDroid).
- [IpaEngine app-mode/service design](ipa-board.md) and [repository structure](structure.md).

**Privacy:** Before publicly posting log archives or recordings, remove phone numbers, verification codes, account identifiers, credentials, tokens, and any other sensitive content.
