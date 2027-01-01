# IPAEngine investigation routes

Start with the [current handoff](../../PENDING.md) if it is not already loaded. Open the most specific matching file directly on `main`. Follow the second link only for the indicated dependency. Repository search returned no hits for PAuth and 30 Hz even though the files contained both terms. The file paths work without search.

| Symptom, term or question | Primary record | Related evidence |
| --- | --- | --- |
| JIT fix, PAuth, fallback misses, traps, FJCVTZS, fast number conversion | [cpu-jit.md](cpu-jit.md) | [CPU time and waits](scheduling-ipc.md) |
| CPU load, nice, QoS, taskset, Perfetto, Mach IPC, semaphore | [scheduling-ipc.md](scheduling-ipc.md) | [PCM writer](audio.md) |
| Stutter, camera lag, high FPS, 30 FPS limit, 30 Hz, GPU release, Turnip, black screen, MPS | [graphics.md](graphics.md) | [Producer waits](scheduling-ipc.md) |
| Open Pack, clipped menu, fullscreen, safe area, viewport, black side bars | [Display sizing](graphics.md#open-pack-clipping) | [Menu reload](loading.md#menu-reload) |
| Sound, skipping, underruns, silence, mixer, audio-effects | [audio.md](audio.md) | [Scheduler controls](scheduling-ipc.md#s20-adb-tests) |
| Double load, Playable, compiler, cache, LazyStore, prefetch, menu reload, WebKit SIGILL | [loading.md](loading.md) | [GPU aborts](graphics.md#graphics-regressions) |
| Build identity, 0.3.17, 103242, migrations, S8+, Aidoku, install, Continue, login, keyboard, kbd, crashes | [compatibility.md](compatibility.md) | [Frenzy evidence](../frenzy-compatibility-notes.md) |
| Performance Edition, perf.2 reboot, PC=0, IOSurface switch | [Performance Edition](compatibility.md#performance-edition) | [I/O and stall counts](loading.md#performance-edition-io) |
| 0.14 Lab, SIGSEGV, ipa-back, 179 files, Highway Afterglow | [Lab startup](compatibility.md#014-lab) | [WebKit SIGILL](loading.md#webkit-crashes) |
| ADB pairing, offline, multiple devices, settings, rollback | [S8 connection](../s8-wireless-adb.md) | [S20 controls](../s20-adb-performance-experiments.md) |
| Download ZIP, Share Logs, Save Logs, MediaStore | [Log export by build](scheduling-ipc.md#log-export-by-build) | [Standalone settings](../s20-adb-performance-experiments.md) |
| Hosted testing, Redroid, emulator, automation, CI | [Hosted evidence](../github-hosted-android-testing.md#automation-coverage) | [Hosted UI](../hosted-android-ui-catalog.md) |
| Logging, missing records, reporter | [Recorder limits](scheduling-ipc.md#recorder-limits) | [Hosted Android](../github-hosted-android-testing.md) |
| APK update, channel, signing, archive, standalone 103242/103243/103244 | [Build identity](compatibility.md#build-identity) | [Publishing](../overlay.md#publishing-a-release) |
| Writer status 3, 525 failures, saved boots | [Standalone short boots](audio.md#standalone-short-boots) | [Offline analysis](scheduling-ipc.md#log-export-by-build) |

## Development history

Start from [main](../../PENDING.md). The original [standalone release](https://github.com/wenli767/IpaEngine/releases/tag/standalone-v0.3.17-103242) preserves the exact APK and source. Superseded source tips are available under `refs/tags/archive/<old-branch>` using the full former branch name. [Archive verification](https://github.com/wenli767/IpaEngine/actions/runs/53190524023). Keep the [keyboard](https://github.com/wenli767/IpaEngine/blob/work/v0.3.17-kbd-auto/PENDING.md) and [graphics recovery](https://github.com/wenli767/IpaEngine/blob/work/v0.3.30-graphics-recovery/PENDING.md) experiments separate.

## Evidence rules

- One result per subsystem. Use a short heading containing the symptom and technical terms. Include date, exact build and device, setting and effective state, observed result, limitation, and a link to evidence. Link a shared experiment from other topics. Keep commands and rollback in the existing guides.
- Distinguish device measurements, owner reports, source or CI checks, and hypotheses. A configuration request alone cannot establish activation. Report missing coverage. Distinguish current and previous boots, and keep conflicting results scoped to their runs.
- Before suggesting a repeat, identify the changed condition or missing measurement. Update the relevant record and keep only active state and one next action in `PENDING.md`. Preserve unique historical evidence via commit links. Exclude raw logs, personal data and IPA files.

## Provenance

December 24–31, 2026 · S20 SM-G981U1, Snapdragon 865 / Adreno 650, Android 13, Frenzy → Tiny You unless specified. Captures differ in interaction, caches, thermal state and duration. Compare like windows only. Source links identify archived evidence, including [the account import](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/performance/local-account-findings.md), [prior handoff](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/PENDING.md) and [ADB results](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/s20-adb-performance-experiments.md). Earlier plans and branch next steps are historical. The [second account summary](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md) is a dated reconstruction from chat snippets. Its private attachment names were omitted. Both source summaries are pinned for provenance. Use the subsystem records for current conclusions.

**Reconciliation rule.** Prefer the matching signed source and same-boot device evidence over plan status or recollection. Preserve owner observations as such. A missing result in one summary does not cancel evidence in the other. The second account’s 30 Hz proposal has a [later owner outcome](graphics.md#30-fps-limit-and-30-hz). Its plan-only labels for 0.3.15 and 0.4.1 are superseded by [device captures](audio.md#writer-and-playback). Its reported JIT lookup count lacks a build and denominator. No raw ZIP was supplied with that summary.
