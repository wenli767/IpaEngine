# CPU scheduling, Mach IPC and recorder limits

[Routes](INDEX.md) · [Build identity](compatibility.md#build-identity) · S20, December 27–31, 2026

**Finding.** Runnable delay and low PCM output coincide on several builds. Some frame gaps coincide with long waits upstream of Android. A shared CPU cause for sound and frame stalls is the owner's hypothesis. The precise blocking or runnable threads have yet to be joined across both symptoms in standalone gameplay. [Writer evidence](audio.md) · [Frame evidence](graphics.md).

## Guest and host CPU

Guest means iOS application and service processes running through iDroid on Android. Their CPU includes app work, instruction handling, guest kernel services and graphics preparation. The separate GPU host accounts for only part of graphics overhead.

- 0.3.3 `d9b91f6`, 78 s Perfetto capture, ~244 guest CPU seconds, ~67 in AppProduction and ~61 in WebKit. Screen recording and trace were separate. [Earlier S20 investigation](https://github.com/wenli767/IpaEngine/blob/d287c20e088e148887ae97e6ce8fbbb2d3356d20/PENDING.md).
- 0.3.7 `5b76296` WebKit main consumed 47.44 CPU s in 63.15 sampled loading seconds. 0.3.8 `769995e` recorded 12.45 CPU s over 13 samples during a 14.06 s gap. Last CPU was 7 at each sample, and the thread was busy during smoother play too.
- Standalone 0.3.17 `2930386`, two short boot-inclusive December 30 captures. GPU host 8.97/52.26 and 4.93/35.95 CPU/wall seconds (17.2% and 13.7% of one core). Busiest generic guest 35.53/48.14 and 32.07/31.87 (73.8% and 100.6%). A multithreaded process can exceed one core. Role 2 alone cannot identify the workload. Frame threads requested nice −8 with CPUs 4–7, no Power HAL hint sessions. [Raw-counter interpretation](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/s20-adb-performance-experiments.md#verified-graphics-path-and-cpu-accounting-december-31-reanalysis).

## Waiting and policy

- 0.3.5 `ca201e5`. After a 10.13 s input pause, delivery gaps 910/953 ms matched compositor submission gaps 895/939 ms. Guest Mach IPC waits 881/932/1,648 ms overlapped. Earlier GPU commands had completed. Waiting thread and destination unknown. Thermal severe began around 167 s, after some gaps.
- 0.3.13 second run. A sampled board IPC wait overlapped ~492 ms of a 531 ms gap. The recorder could not identify the waiting thread.
- 0.3.16 `593f3df` corrected two reproduced guest priority-policy defects. Owner reported no noticeable gameplay or load improvement. On experimental 0.3.17 `a760a8b` the WebKit GPU worker semaphore wait from 95.960 to 100.295 s covered a 4.049 s delivery gap. The dependency and release source are unknown. [Compiler and networking waits](loading.md).
- 0.4.1 `d713ffb` included common Mach IPC reductions. No controlled isolated benefit. Later evidence found the PCM writer already at nice −6 in 0.3.18. The 0.3.20 analysis and 0.3.22 measurements distinguish a requested guest time constraint from effective Linux scheduling. No proof that a specific policy request reached the exact writer port across all runs. [Audio results](audio.md#writer-and-playback).

## S20 ADB tests

January 1 replay of the [two saved short boots](audio.md#standalone-short-boots) found neither `QoS niceness off` nor `--no-qos-nice` in the available logs, including current and previous kernel logs. No verified argument-file readback. On [103242](https://github.com/wenli767/IpaEngine/blob/293038654fb079bf8d907b57b849f82cea30119a/overlay/kernel/threads.cpp#L85-L100), override and initialization errors can be silent. Absence cannot prove activation. The [103244 candidate](https://github.com/wenli767/IpaEngine/blob/aa653692c64333c49827c888ae2c7f3ead4c113f/overlay/kernel/threads.cpp) reports requested state, eligibility and reason at initialization. Even eligibility does not prove each thread received its requested priority.

Standalone 0.3.17, December 31. Fixed-performance mode gave no meaningful benefit. Owner reported restoring default power with Auto refresh and preload, with no independent power readback. `taskset -p 0` returned `ff` for the temporary command. Target process access was denied. The [thread listing](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md#8-audio-what-the-evidence-actually-says) had 11 `launchd` and six `libikernel.so` threads. Android `audioserver`, hardware audio services and generic process labels could not identify the exact guest PCM writer. Old PIDs cannot be reused. Avoid blind pinning or priority changes.

`--no-qos-nice` disables guest-to-host nice changes while preserving guest policy. No trustworthy activation plus outcome pair was recovered. Check the same boot for `QoS niceness off` before considering any comparison. If already off, a repeat adds no information. Prefer existing scheduler evidence for exact runnable vs blocked times or logging overhead. [Settings and reversible controls](../s20-adb-performance-experiments.md#cpu-scheduling-follow-up-2026-12-31).

## Log export by build

- For a private standalone Share Logs ZIP use `python3 tools/performance/report.py "$ZIP"`. Add `--window START_SECONDS END_SECONDS` using recorder-relative times. It groups retained Android apply gaps over 100 ms by generation, compares observed GPU, host and audio counts in the same interval and decodes writer statuses. Check retention and coverage before drawing conclusions.
- For experimental 0.3.20–30 schema 3 exports use `python3 tools/performance/assessment.py "$ZIP"`. [The corrected parser](https://github.com/wenli767/IpaEngine/commit/2294301f5fbe6fc088c912ef174fcf4dac0f40f6) requires matching source metadata, pin, active boot and installed version, plus App version starting in 0.3.22. Synthetic tests cover accepted and rejected joins. It cannot add missing provenance to an old ZIP. The optional `ipa_capture.py` is exclusively for experimental 0.3.30 (103342). Keep private captures out of Git.

Use one bounded opt-in capture when existing evidence cannot answer a specific question. Preserve the same boot, app/scene state and timestamps across PCM, frame, CPU and I/O evidence. Separate shell activity and previous boots. For each failing interval, identify the first delayed observable stage and which dependency remains unobserved. Opening and Playable are manual markers and require a valid pair.

| Build | Available evidence |
| --- | --- |
| Standalone 0.3.17 `2930386` | [Settings and Share logs](../s20-adb-performance-experiments.md#standalone-v0317-settings-inventory-2026-12-31). The device supplied Share logs exports. |
| Experimental 0.3.27 `70a5c09` | [Release workflow](https://github.com/wenli767/IpaEngine/blob/70a5c09e54566a84212ac207727f32d6ef847352/.github/workflows/v0.3.27-xr-partial-map-apk.yml) checks the Save Logs action and MediaStore. [Settings source](https://github.com/wenli767/IpaEngine/blob/70a5c09e54566a84212ac207727f32d6ef847352/overlay/app/src/dev/idroid/panel/IpaSettingsActivity.java) calls `saveToDownloads` for Android 10+, sharing on older supported versions. |
| Recovery 0.3.30 `adb9b3ae` | [Settings source](https://github.com/wenli767/IpaEngine/blob/adb9b3ae1d758096f650b42b2a04191fbf9e2a41/overlay/app/src/dev/idroid/panel/IpaSettingsActivity.java) also uses the Downloads path. |
| Performance Edition perf.5 | [Ported settings source](https://github.com/wenli767/IpaEngine/blob/86091fdc1bafdd9d24bbc6d5d368f78c8c4ee1cf/overlay/app/src/dev/idroid/panel/IpaSettingsActivity.java) exists. No installed perf.5 result established. |

Source verifies wiring. Completion of an end-to-end Downloads save on every shipped APK remains unconfirmed. Preserve a generated ZIP privately if export fails. Do not substitute a separate recording UI or assume standalone exposes the controls of another package.

## Recorder limits

- 0.3.5 `ada8762` overwrote ~8.96 million guest events, leaving ~6.4 s. Revision `ca201e5` retained 154,251 records over ~224 s in 32 MiB with six summary drops. The original reporter excluded role 6 and assumed GPU host and relay peer identity matched. 0.3.6 `a7508c1` improved compositor and relay joins and added a logging switch. A controlled on/off benefit remains unestablished.
- 0.3.7 added manual markers and queue/resource observations, 0.3.8 driver allocation and pool sampling, 0.3.10 ISA sampling, 0.3.14 attributed waits and bridge/track counters. Initial local 0.3.15 work had uncertain provenance. The signed `b535f02` device result is available independently.
- Experimental 0.3.17 schema 3 enrolled the writer by lifetime and reserved compiler sampling capacity. Six guest and eight summary drops across 197,487 records. The 119 valid polls preceded three target failures near disconnect. Standalone had no valid writer polls in the long capture. Check interval-level loss, lifetime and stale status before using totals. Sampler p95 89.29 ms vs 87.96/96.57 on 0.3.16/15 in unmatched runs. Native overhead, 240 s stress and distinct scene detection remained open.
- The old offline parser rejected valid events 125–127. Corrected replay recovered 50/69 rows in 0.3.18/0.4.1. The 0.3.23 assessment version gate suppressed valid data, manually matched to source and boot. 0.3.24 corrected the assessor. Check partition, schema, loaded version, active boot and previous log separately.

Evidence — [historical probes](https://github.com/wenli767/IpaEngine/blob/7659f7814ccd7861984f4ae0b324bfae3aa395b0/PENDING.md), [v0.3.18 and v0.4.1 forensics](https://github.com/wenli767/IpaEngine/blob/166e25cba5af4b45f50a5f37319d9276b3ab4ede/docs/v0.3.19-existing-capture-forensics.md), [policy review](https://github.com/wenli767/IpaEngine/blob/f296347e03ea45acee70c20faf0fdf20c957a442/docs/v0.3.21-root-cause-development-plan.md), [0.3.23 results](https://github.com/wenli767/IpaEngine/blob/e02d64bdd6d6efa0e317f3dbc5defc24b33f0a8e/PENDING.md), [0.3.24 audit](https://github.com/wenli767/IpaEngine/blob/f23d9afce7ef9b641036f860370e6d4284018fb3/docs/v0.3.24-implementation-audit.md).
