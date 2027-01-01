# Audio skips, PCM production and Android playback

[Routes](INDEX.md) · [Build identity](compatibility.md#build-identity) · S20, December 28–31, 2026

**Finding.** The guest often supplied PCM below the playback rate. The Android player inserted silence during recovery. Several experimental builds show the writer waiting to run. The first missed guest callback and the cause of the current standalone interruptions remain unresolved.

## Standalone 0.3.17 · 2930386

December 30 long capture, 592 re-primes and 1,109 AudioTrack underruns. All 525 targeted writer samples returned legacy status 3. The sampler also uses this code when the initial process or task stat read fails. Stale identity alone is unproven. Partitions overwrote older records. The counters cannot establish when individual audible glitches coincided with frame gaps. [Archived run](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/PENDING.md).

December 31 owner report, normal Android mixer via internal `audio-effects=true`, removing the low-latency flag. Perhaps slightly better, no meaningful improvement. Activation and rollback were not independently read back. No Hardware or System audio effects control in the [standalone settings](../s20-adb-performance-experiments.md#standalone-v0317-settings-inventory-2026-12-31). Do not infer the current mixer state.

## Standalone short boots

January 1 offline replay of two private December 30 S20 Share Logs exports, version 0.3.17, standalone019, schema 3. Logging was selected and attached. The exports identify version and package but do not attest a source digest. No Playable markers. Do not pool these with the long recording.

| Export time | Boot | Event 122 success / target unavailable / legacy status 3 | Event 97 counter samples |
| --- | --- | --- | --- |
| 21:11:07 | 29622373895937 | 30 / 22 / 0 | 28 |
| 21:30:20 | 30792679841376 | 19 / 13 / 4 | 22 |

[The offline reporter](../../tools/performance/report.py) joins each successful status to the immediately preceding event 116 for its sampler. Adjacent polls must have the same generation, writer and sampler, nondecreasing counters and at most 1.5 s separation for the one-second sampler. Failed polls break continuity.

| Export time | Valid intervals | Covered | Running | Runnable waiting |
| --- | ---: | ---: | ---: | ---: |
| 21:11:07 | 17 | 17.769 s | 1.605 s | 0.440 s |
| 21:30:20 | 8 | 8.357 s | 0.582 s | 0.277 s |

All 28 and 22 retained re-prime/underrun counter pairs respectively were zero. Neither retained a positive AudioTrack underrun delta event. These are boot-inclusive recordings. Neither proves uninterrupted audio or an in-game scheduling cause. Count event 122 rows once per boot, even after writer re-enrollment. [Reporter](https://github.com/wenli767/IpaEngine/blob/679482f11632f5a99fc4f22942f3cd752adbd3c8/tools/performance/report.py) · [Frame intervals](graphics.md#standalone-and-hardware-acceleration) · [QoS check](scheduling-ipc.md#s20-adb-tests).

## Writer and playback

Measurements below use different durations, settings and cache states. Track counts are cumulative unless a window is stated. They cannot count what a listener heard.

| Build | Evidence |
| --- | --- |
| 0.3.13 `29319ec` | Owner recording had 15 near-silent intervals of ~30–60 ms around 41–55 s despite smoother play. |
| 0.3.14 `e7d2f9b` | Owner reported unchanged skipping. ~46,353 frames/s at the bridge vs 48,000 nominal. 277 underruns and 148 re-primes requested 3.70 s of zero padding. No in-play overflow or send backpressure observed over 59.41–98.48 s. [Interval evidence](https://github.com/wenli767/IpaEngine/blob/7659f7814ccd7861984f4ae0b324bfae3aa395b0/docs/v0.3.15-gameplay-performance-plan.md). |
| 0.3.15 `b535f02` | ~42.3k supplied vs ~47.5k playback head frames/s. Retained writes accepted and final downstream bytes reconciled. |
| 0.3.16 `593f3df` → experimental 0.3.17 `a760a8b` | First 40 s after Playable, supply/head 44,424/47,711 → 44,661/47,661 frames/s. Underrun/re-prime increments 188/108 → 176/97. In 0.3.17 the last retained writer totals show 44,762,112 bytes attempted and accepted over 43,132 calls. |
| 0.4.0 `7ea23b1` | Low/high contention quartiles ~47,155/42,042 frames/s. Delay vs supply r≈−0.86. Owner still heard glitches. First 34 s had 135 underruns vs 141 on experimental 0.3.17. |
| 0.4.1 `d713ffb` | Later analysis verified a 223,033-record export despite the earlier pending handoff. Over 67 intervals, delay vs supply r≈−0.869 and delay vs underruns r≈+0.874. No isolated QoS benefit established. |
| 0.3.18 | The 75.02–121.14 s enrolled span averaged ~28.3k accepted frames/s. In 36 intervals r≈−0.892 and +0.838 respectively. Measured nice −6, event 126 action 1 already sufficient, so the priority repair made no change. 504 re-primes, 922 underruns. Android padded 12.7 s including track starts, of which re-primes accounted for 12.6 s. Explicit skips 31,744 bytes (~83 ms). |
| 0.3.20 | Account report, ~21.73 s supplied in ~25 s, ~5.08 s writer runnable delay, 366 underruns, 204 restarts, zero recorded relay drops. Capture source identity incomplete. Later planning documents report normal Linux scheduling at nice −6 despite guest time-constraint requests. |
| 0.3.21 `243faff` | [Second account](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md#8-audio-what-the-evidence-actually-says) reports 11 guest policy acknowledgments and ~5.25 s runnable wait over 32.46 s with the writer still SCHED_OTHER, nice −6. The summary does not establish that all 11 requests belonged to that writer. |
| 0.3.22 `fa9d56a` | 15.66 s runnable delay across 79.77 s of valid intervals, SCHED_OTHER nice −6. The branch counts 598 recovery events separately from 603 cumulative re-primes and 1,101 underruns. The second account described 598 as re-primes. Use the distinct counter definitions. No observed relay loss. |
| 0.3.23 `4c36104` | 12.630 s runnable delay over 70 verified intervals. The second account also reports SCHED_OTHER at nice −6. 352 re-primes, 636 underruns over 134.639 s. 25,407,232 bytes forwarded = 25,335,296 read + 71,936 skipped. 8.825 s inserted. |
| 0.3.24 `b4e8cc3` | 759 re-primes, 1,381 underruns over 158.210 s. 32,629,760 forwarded = 32,601,088 read + 28,672 skipped. 107.534 ms blocking write. Initial prime plus 759 re-primes added 7,296,000 bytes (19 s). |
| 0.3.25 `b06b3ca` | 3 starts + 226 re-primes = 5.725 s padding. 411 underruns. One 299.598 ms blocking AudioTrack write. No verified writer scheduling join. |

**Experimental 0.3.17 writer detail.** 119 consecutive valid polls covered 125.66 s (54.70 running, 21.39 runnable waiting, 49.57 residual). First 40 s after Playable covered 38.38 s (16.17 running, 6.05 waiting, 16.16 residual). Across 117 paired ~1 s intervals, queue delay vs production r=−0.828. Low/high delay quartiles averaged 46.10k/41.60k frames/s. Residual includes sleep, blocking and unknown time. Interpolation and correlation cannot establish a missed deadline.

## What the source explains

`AudioLink.java` inserts a 25 ms zero cushion on prime and when playback catches up. At 48 kHz stereo Float32 each adds 9,600 bytes. The sum measures injected PCM across a session, not continuous silence. Accepted guest writes alone cannot exclude later queue trimming or a disconnected client.

Pinned iDroid includes source for `guest/audio/idroid_audio.c`. Its nonblocking write can fail without retry and its clock can skip missed periods. No matched first-stage failure was demonstrated. The Linux APK build ships a prebuilt arm64e plug-in. Changing its behavior requires a separate build path. Check [policy and thread identity](scheduling-ipc.md#waiting-and-policy) before revisiting priority changes.

Evidence — [writer capture](https://github.com/wenli767/IpaEngine/blob/7659f7814ccd7861984f4ae0b324bfae3aa395b0/PENDING.md), [0.3.14](https://github.com/wenli767/IpaEngine/blob/b0f70ae1e260917e0096fc81a7cf072a5be4b53c/PENDING.md), [0.4.0](https://github.com/wenli767/IpaEngine/blob/f17647d7b2e128b13b5a5fe1609dbe52030ec695/PENDING.md), [v0.3.18 and v0.4.1 forensics](https://github.com/wenli767/IpaEngine/blob/166e25cba5af4b45f50a5f37319d9276b3ab4ede/docs/v0.3.19-existing-capture-forensics.md), [account report](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/performance/local-account-findings.md#5-audio-continuity), [0.3.22](https://github.com/wenli767/IpaEngine/blob/1fcaedd0aff977249bfa024f296542650d30be92/PENDING.md), [0.3.23](https://github.com/wenli767/IpaEngine/blob/e02d64bdd6d6efa0e317f3dbc5defc24b33f0a8e/PENDING.md), [0.3.24](https://github.com/wenli767/IpaEngine/blob/f23d9afce7ef9b641036f860370e6d4284018fb3/PENDING.md), [0.3.25](https://github.com/wenli767/IpaEngine/blob/b3924eadc2dd7a47d84b49533018fafdd1747a39/PENDING.md).
