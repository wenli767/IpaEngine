# Galaxy S20 standalone controls and ADB rollback

**Runtime:** Galaxy S20 SM-G981U1, Snapdragon 865, Android 13; installed IPAEngine standalone **v0.3.17** (versionCode `103242`, package `dev.wenli767.ipaengine.standalone019`); Frenzy → Tiny You.

This page preserves settings, commands and rollback for the December 30–31 tests. [Experiment results by symptom](investigation/INDEX.md) · [Original evidence](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/s20-adb-performance-experiments.md) · [S8 pairing and target selection](s8-wireless-adb.md).

Confirm the package and S20 before use. Examples below assume exactly one connected device. Save work before stopping iOS. Preserve existing arguments and preference backups. The old commands record past actions. No repeat or further fetching is requested.

## Existing measured evidence (before this ADB exchange)

[Visible frame gaps and driver](investigation/graphics.md#standalone-and-hardware-acceleration) · [Audio counters](investigation/audio.md) · [Demand-page waits](investigation/loading.md#lazystore-and-preload).

## Tests and observations from the ADB conversation

[Clock and affinity results](investigation/scheduling-ipc.md#s20-adb-tests). The observed `ff` mask belonged to the temporary `run-as` command. Never use historical PIDs for a new boot.

## Completed experiment: guest 30 Hz limit

[Owner outcome and uncertainty](investigation/graphics.md#30-fps-limit-and-30-hz). [Kernel.java](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/app/src/dev/idroid/panel/Kernel.java) reads one argument per line. The test began with no `files/ikernel.args`. The historical write below would replace any existing arguments. Use only when the file is absent and iOS is stopped.

```sh
printf '%s\n' --refresh 30 | adb shell run-as dev.wenli767.ipaengine.standalone019 tee files/ikernel.args
```

Verify the exact two-line content:

```sh
adb shell run-as dev.wenli767.ipaengine.standalone019 cat files/ikernel.args
# --refresh
# 30
```

Restarting iOS applies boot arguments. To roll back a file containing only these two test arguments, stop iOS first.

```sh
adb shell run-as dev.wenli767.ipaengine.standalone019 rm files/ikernel.args
```

If unrelated arguments exist, preserve them and remove only the test pair. Restore the original state before restarting iOS. The Android default power policy command was as follows.

```sh
adb shell cmd power set-fixed-performance-mode-enabled false
```

The owner reported completing the combined rollback. The effective refresh and power policy were not independently read back.

## December 31 preload follow-up

[Settings readback, completed prefetch batches and owner direction](investigation/loading.md#lazystore-and-preload).

The existing `interaction.profile` in standalone source `2930386` requests the first 32 MiB of AppleColorEmoji and the first 32 MiB of dyld cache `.26.dyldreadonly`. `LazyStore.start` schedules it only for Apple IPSW source, phone mode, sufficient free storage and unmetered network. The prior stalls implicated those file families, but exact offset coverage is not yet established.

## Standalone v0.3.17 settings inventory (2026-12-31)

Inspected the owner's saved `IPAEngine-0.3.17-Standalone.apk`, SHA-256 `380b872ceb8d7bc9457563cefd01917913f235011988dc9dd5ccd7a7ca87c274`. Manifest matches package `dev.wenli767.ipaengine.standalone019`, versionName 0.3.17, versionCode 103242, and resources identify iDroid 0.11.0. The compiled `IpaSettingsActivity.render` references the following labels; the matching [source](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/app/src/dev/idroid/panel/IpaSettingsActivity.java) establishes behavior and visibility.

| Section | Visible controls in order |
|---|---|
| General | Theme (Follow system / Light / Dark), Language |
| iOS | Graphics (Sharp 3× / Fast 2×), Performance overlay, Logging, Performance logging (only when Logging is on), Experimental GPU block release, JIT PAuth optimization (experimental), Fast number conversion (experimental), Preload iOS files, Battery optimization, Stop iOS, Share logs (only when Logging is on) |
| About | Version / Check for updates, Based on iDroid 0.11.0, Licenses |

**Absent from this screen:** Hardware settings, System audio effects, refresh-rate selector, and other upstream iDroid settings. The APK also packages a separate non-exported upstream `SettingsActivity` for internal links. Its settings cannot be assumed to be exposed in the normal IPAEngine screen. `AudioLink.systemAudioEffects()` instead reads the internal `shared_prefs/panel.xml` boolean `audio-effects`; an ADB-only test can change this key without a build. The earlier suggestion to open Hardware settings was incorrect for this standalone screen.

Inventory verifies the matching APK, not a live S20 UI dump. Current selections other than observed preload are unverified.

## CPU scheduling follow-up (2026-12-31)

[January 1 saved-log check](investigation/scheduling-ipc.md#s20-adb-tests) was inconclusive. Select the intended S20 with `adb -s "$SERIAL"` when multiple devices are listed.

[Experiment status and limits](investigation/scheduling-ipc.md#s20-adb-tests) · [Normal mixer result](investigation/audio.md). For `--no-qos-nice`, source `2930386` parses the argument in `overlay/kernel/main.cpp` and gates `threads::g_nice_usable` in `overlay/kernel/threads.cpp`. Read the active boot log and argument file first.

```sh
adb shell run-as dev.wenli767.ipaengine.standalone019 grep -F 'QoS niceness off' files/ikernel.log
adb shell run-as dev.wenli767.ipaengine.standalone019 cat files/ikernel.args
```

A matching current-boot message indicates mapping was disabled. Check log coverage and boot identity before interpreting a missing line. If comparing policies later, vary only that argument across iOS boots and restore the prior file afterward.

## Verified graphics path and CPU accounting (December 31 reanalysis)

[Physical Adreno and Turnip](investigation/graphics.md#standalone-and-hardware-acceleration) · [Host and guest CPU](investigation/scheduling-ipc.md#guest-and-host-cpu).

## JIT PAuth reanalysis (December 31)

[Activation and eligibility by build](investigation/cpu-jit.md).
