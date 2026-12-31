# Galaxy S20: reversible ADB performance experiments

**Last updated:** 2026-12-31  
**Status:** Owner reports no improvement with 30 Hz; possible small improvement after restoring Auto and enabling preload. Last logged interaction prefetch finished successfully.  
**Runtime:** Galaxy S20 SM-G981U1, Snapdragon 865, Android 13; installed IPAEngine standalone **v0.3.17** (versionCode `103242`, package `dev.wenli767.ipaengine.standalone019`); Frenzy → Tiny You.

## Goal and constraints

Identify whether **gameplay stuttering, glitchy audio, or slow loading** improve under a *temporary, reversible, ADB-only correction*. The owner wants to avoid repeated APK builds/reinstalls, re-downloading the iOS runtime, repeated long log captures, and speculative source changes. Preserve this working standalone installation, iOS/Frenzy data, and its functioning standard keyboard. Do not assume a control exists in the on-device Settings UI merely because a setting appears in source.

This is an experiment ledger, **not proof of a root cause or an implemented IPAEngine fix**. Established compatibility/history remains in [Frenzy compatibility notes](frenzy-compatibility-notes.md); current project status is in [PENDING.md](../PENDING.md).

## Existing measured evidence (before this ADB exchange)

The **22:11–22:27 December 30** standalone session already recorded visible frame delivery as low as ~14–30 FPS in some windows, with active gaps of **2.359 s**, **3.119 s**, and **1.116 s**. The first two long gaps aligned with **WebKit blocking on LazyStore** for AppleColorEmoji font segments and dyld shared-cache pages, with individual fetch waits of roughly **0.6–1.14 s**. The corresponding GPU submission gap and very low Android receive-to-apply latency make producer-side demand paging a plausible contributor to *those specific stalls*, not proof that all stutter comes from LazyStore.

Audio counters ended at **592 re-primes** and **1,109 Android AudioTrack underruns**; the intended speaker-writer scheduler probe failed **525/525 samples** with status 3 (stale/reused/changed target). These counters do not establish the exact audio interruption cause. Prior isolated writer scheduling measurements suggested runnable queue delay, but not yet a validated fix for this standalone session. See [PENDING.md](../PENDING.md) for the scoped evidence and limitations.

## Tests and observations from the ADB conversation

| Experiment/check | Observed outcome | Interpretation / status |
| --- | --- | --- |
| `adb shell cmd power set-fixed-performance-mode-enabled true` | Owner reported **no meaningful improvement**. | CPU/GPU clock stabilization alone did not materially help in this test. `false` was provided as rollback, but **rollback execution was not confirmed**. |
| `run-as … taskset -p 0` | Returned **current affinity mask `ff`**. | All eight numbered cores were eligible for the temporary command process; **not** a measurement of IPAEngine's PCM writer. The earlier shell-invoked `taskset -p $$` command gave a syntax/argument error and was corrected. |
| `ps -A -T` process/thread inventory | Host app PID **8158**; `libikernel.so` process PID **22672**; system `audioserver` / `android.hardware.audio.service` entries. Aggregated `libikernel.so` threads: **11 `launchd`**, **6 `libikernel.so`**. | Those PIDs were **transient** and should never be reused after a restart. Generic names do **not** identify the PCM writer. |
| `adb shell run-as dev.wenli767.ipaengine.standalone019 taskset -ap 22672` | **Permission denied**. | Current `run-as` access was insufficient for this target operation. Do not try blind thread pinning; this does not prove that every possible ADB control is inaccessible. |
| Read `shared_prefs/panel.xml` for `refresh_mode`, GPU options, etc. | Owner reported **defaults** / no matching explicit override. | No explicit refresh preference was found. User reported that the suggested refresh-rate control **is not present in their IPAEngine UI**, despite the source containing an internal setting. |
| `adb shell run-as dev.wenli767.ipaengine.standalone019 cat files/ikernel.args` | **No such file**. | There was no existing manual iOS boot-argument override when checked. This was **before** the 30 Hz write was proposed. |

**Lesson:** Do not present source-defined internal settings as confirmed visible UI features. Keep host Android scheduling and the guest iOS PCM-writer scheduler distinct; cannot safely change an unknown TID. ADB read failures and generic process names are not evidence that changing CPU affinity will improve audio.

## Completed experiment: guest 30 Hz limit

**Owner reports no improvement; exact argument acceptance was not independently verified.** The exact installed-version reference [`2930386`](https://github.com/wenli767/IpaEngine/commit/293038654fb079bf8d907b57b849f82cea30119a) contains [`Kernel.java`](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/app/src/dev/idroid/panel/Kernel.java), which reads **one boot argument per line** from the optional private `files/ikernel.args` and appends the arguments when booting iOS. Its GPU startup code recognizes `--refresh`. This provides a **source-supported, boot-scoped candidate**, but actual S20 behavior remains unverified.

With the iOS instance stopped, on the already-connected ADB host (Termux), write:

```sh
printf '%s\n' --refresh 30 | adb shell run-as dev.wenli767.ipaengine.standalone019 tee files/ikernel.args
```

Verify the exact two-line content:

```sh
adb shell run-as dev.wenli767.ipaengine.standalone019 cat files/ikernel.args
# --refresh
# 30
```

Then restart **iOS only**, not Android and not the app installation. Briefly compare Tiny You's **audio stability**, **frame pacing**, and **responsiveness** against the same scene, noting that intentionally limiting to 30 Hz reduces maximum smoothness and **cannot by itself eliminate demand-page stalls**. Do not request another log ZIP just to run this simple A/B check.

Rollback, preferably after stopping iOS, then restart iOS:

```sh
adb shell run-as dev.wenli767.ipaengine.standalone019 rm files/ikernel.args
```

Verify rollback if needed with `cat files/ikernel.args` returning “No such file”. **Do not delete the file blindly if it has acquired other unrelated arguments in the meantime**; inspect it first. The checked pre-test state was no file.

Separately, if fixed-performance mode was left enabled, restore default Android policy with:

```sh
adb shell cmd power set-fixed-performance-mode-enabled false
```

The command to turn it off was previously given, but execution has **not** been verified.

## December 31 preload follow-up

The owner reports no meaningful benefit from 30 Hz and says they completed the ADB block that force-stopped IPAEngine, removed `files/ikernel.args`, restored Android's default performance policy and wrote `preload=true` to `shared_prefs/lazy_store.xml`. After reopening and testing Tiny You, the owner said it may be a little smoother, but not by much. The individual settings and actual prefetch completion have not been read back; the combined changes and previously cached pages prevent attributing the small subjective change to preload alone.

The existing `interaction.profile` in standalone source `2930386` requests the first 32 MiB of AppleColorEmoji and the first 32 MiB of dyld cache `.26.dyldreadonly`. `LazyStore.start` schedules it only for Apple IPSW source, phone mode, sufficient free storage and unmetered network. The prior stalls implicated those file families, but exact offset coverage is not yet established.

**ADB readback:** `lazy_store.xml` contains `preload=true`; `store.progress` returned `0 0 425984 0 1` (ended, 416 KiB fetched across that store session; not proof of profile success). Cumulative `store.log` shows interaction requests with 58 then 36 missing ranges. The latter logged 4 batches, 14.2 MB downloaded, 23.9 MB of files in 10 s, **0 failed**. The first request has no matching completion summary in the supplied excerpt. The success confirms the last logged prefetch completed without reported batch failures; it does not establish that every future-needed page is present or that playback improved quantitatively.

**Owner direction:** Stop the fetch investigation after the successful preload and limited subjective improvement. Do not ask for more fetch checks. Continue with the separate audio/producer scheduling issues in `PENDING.md`. This is a prioritization decision, not proof that no demand fetch can ever cause a stall.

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

Owner reports the normal Android mixer attempt was maybe a little better but not meaningfully. They suspect a shared CPU issue for audio and FPS, with loading separate. The older v0.3.17 experimental capture showed PCM writer runnable queue delay (6.05 s over 38.38 s of gameplay) inversely associated with PCM supply. Current standalone did not successfully sample the exact writer, so the common cause is still a hypothesis. No further fetch investigation requested.

Standalone source `2930386` parses `--no-qos-nice` in `overlay/kernel/main.cpp` and gates `threads::g_nice_usable` in `overlay/kernel/threads.cpp`. When active, the default maps guest QoS to host Linux nice deltas; constrained policy may reject boosts. The override leaves guest policy state but skips nice changes. Check `files/ikernel.log` for `QoS niceness off` before the test (a matching message means the mapping was already disabled at boot). Compare default versus override, one boot at a time, preserve any unrelated arguments, and restore the original state. A lack of improvement calls for a targeted system scheduler trace (Perfetto), or testing existing logging overhead if still enabled. Prior affinity attempt was denied; fixed-performance mode and rate limit gave no meaningful benefit. No source change or APK is required for the reversible comparison.

## Verified graphics path and CPU accounting (December 31 reanalysis)

Both owner-provided standalone log exports ending 20261230-211107 and 20261230-213020 identify `Turnip, YES` and `libvulkan_freedreno.so`; the first also documents unsuccessful system-driver attempts. The GPU host uses the physical Adreno Vulkan device, not a software rasterizer, and the frame threads are assigned CPUs 4–7 with requested nice −8. The host also reported no Power HAL hint sessions. `Gpu.supportsRenderBoxGpu` defaults to false on Turnip, so the specific RenderBox path is CPU-side unless overridden; full app/compositor GPU support remains available. The recorded display mode is 1170×2352@3; JIT PAuth enabled, Fast number conversion and deferred GPU release disabled in both stored exports. Current setting changes after those captures are unverified.

CPU accounting from schema-3 process event 22 (100 ticks/sec; role 3 = `libgpuhost.so`, role 2 = generic `libikernel.so` guest) in the two short, boot-inclusive captures: GPU host 8.97 CPU s / 52.26 wall s (17.2% of one logical CPU) and 4.93 / 35.95 (13.7%). Highest generic guest process 35.53 / 48.14 (73.8%) and 32.07 / 31.87 (100.6%); aggregate process CPU can exceed one core. These samples are not a long, controlled gameplay-only window. Translation or CPU rendering may also execute in guest processes, so the lower host CPU does not exclude them. Preserve actual driver/mode evidence and do not ask the owner to repeat known driver checks. No isolated attribution of guest CPU or shared audio/frame cause yet.

## JIT PAuth reanalysis (December 31)

In both short standalone captures, `device.txt` records JIT PAuth selected and fast conversion off. Guest event 95 code 4 records requested=1, enabled=1. In each archive, the same anonymous guest process which has the highest measured CPU use (alias 140 in 21:11; alias 139 in 21:30) emits JIT patch eligibility miss samples 1, 2, 4, 8, 16, 32, 64 with state 0 (the trapping address falls in neither a tracked origin nor an executable alias). Neither archive contains a positive patch event 94. Guest partition had 0 overwrites in both (2 drops in first, 0 in second); these short boot-inclusive samples cannot prove absence of patches in longer gameplay. Source `isa_compat.cpp` and `jit_pauth.h` establish meanings. The earlier separately packaged v0.3.17 diagnostic build documented positive patch evidence (>=32,768); investigate the standalone eligibility/range registration difference before claiming the JIT fix is effective here. This is a concrete CPU lead; a causal stutter/audio link remains unverified.
