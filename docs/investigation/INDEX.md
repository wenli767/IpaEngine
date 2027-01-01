# IPAEngine investigation routes

Start with the [current handoff](../../PENDING.md) if it is not already loaded. Open the first matching file directly on `main`. Follow the second link only for the indicated dependency. Repository search returned no hits for PAuth and 30 Hz even though the files contained both terms. The file paths work without search.

| Symptom, term or question | Primary record | Related evidence |
| --- | --- | --- |
| JIT fix, PAuth, traps, FJCVTZS, fast number conversion | [cpu-jit.md](cpu-jit.md) | [CPU time and waits](scheduling-ipc.md) |
| CPU load, nice, QoS, taskset, Perfetto, Mach IPC, semaphore | [scheduling-ipc.md](scheduling-ipc.md) | [PCM writer](audio.md) |
| Stutter, camera lag, high FPS, 30 FPS limit, 30 Hz, GPU release, Turnip, black screen, MPS | [graphics.md](graphics.md) | [Producer waits](scheduling-ipc.md) |
| Sound, skipping, underruns, silence, mixer, audio-effects | [audio.md](audio.md) | [Scheduler controls](scheduling-ipc.md#s20-adb-tests) |
| Double load, Playable, compiler, cache, LazyStore, prefetch, menu reload, WebKit SIGILL | [loading.md](loading.md) | [GPU aborts](graphics.md#graphics-regressions) |
| Build identity, 0.3.17, 103242, migrations, install, Continue, login, keyboard, kbd, crashes | [compatibility.md](compatibility.md) | [Frenzy evidence](../frenzy-compatibility-notes.md) |
| ADB pairing, offline, multiple devices, settings, rollback | [S8 connection](../s8-wireless-adb.md) | [S20 controls](../s20-adb-performance-experiments.md) |
| Logging, missing records, reporter, hosting, CI | [Recorder limits](scheduling-ipc.md#recorder-limits) | [Hosted Android](../github-hosted-android-testing.md) |

## Evidence rules

- One result per subsystem. Use a short heading containing the symptom and technical terms. Include date, exact build and device, setting and effective state, observed result, limitation, and a link to evidence. Link a shared experiment from other topics. Keep commands and rollback in the existing guides.
- Distinguish device measurements, owner reports, source or CI checks, and hypotheses. A configuration request alone cannot establish activation. Report missing coverage. Distinguish current and previous boots, and keep conflicting results scoped to their runs.
- Before suggesting a repeat, identify the changed condition or missing measurement. Update the relevant record and keep only active state and one next action in `PENDING.md`. Preserve unique historical evidence via commit links. Exclude raw logs, personal data and IPA files.

## Provenance

December 27–31, 2026 · S20 SM-G981U1, Snapdragon 865 / Adreno 650, Android 13, Frenzy → Tiny You unless specified. Captures differ in interaction, caches, thermal state and duration. Compare like windows only. Source links identify archived evidence, including [the account import](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/performance/local-account-findings.md), [prior handoff](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/PENDING.md) and [ADB results](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/s20-adb-performance-experiments.md). Earlier plans and branch next steps are historical. Evidence from the other account is included only where it already appears in the repository.
