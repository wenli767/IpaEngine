# IPAEngine performance handoff

**December 27, 2026** · Active branch [work/v0.3.2-preload](https://github.com/wenli767/IpaEngine/tree/work/v0.3.2-preload). [64e493f](https://github.com/wenli767/IpaEngine/commit/64e493f59fe800c6f74bf7a13ec023f2d5d470d0) builds on the verified [0.3.1 keyboard experiment](https://github.com/wenli767/IpaEngine/commit/76325f5bcc33c6de41baa171779e80742b80619b), upstream 0.3.0 (`7096030`) and fork guidance from main (`e5246d9`). The iDroid v0.11.0 pin remains `4dd8a9a`. The earlier experimental service controls remain on their original branches. No public release or tag.

## Device evidence

The owner confirmed number entry and a persistent login after restarting past a stall on the final verification digit. Neither export captures that stall. On the Galaxy S20 SM-G981U1 (Snapdragon 865, Android 13) both subsequent runs used 0.3.1-test.76325f5, standard keyboard, keyboard trace off and an iOS 27.2.1 (24B156) firmware source.

With per-app recording off, foreground request to first scene content fell from 131.334 to 39.170 s. Two new shared-cache pages occupied 37.682 s. All nine tap releases and an unanswered Back fell within two slow emoji font reads. The cache was warmer as well. The contribution of logging is unknown. See [the comparison and limits](docs/frenzy-compatibility-notes.md#repeat-with-recording-off).

## Experiment

**Settings → Preload iOS files** is off by default. It starts a background request on unmetered iOS startup, targeting up to 64 MiB of missing shared-cache and font data. The option leaves keyboard modes, recording, graphics and other services as they were. It does not reset guest data. See [scope and verification](docs/frenzy-compatibility-notes.md#optional-preload-trial). The new build has no device result yet.

[Run 52161092096](https://github.com/wenli767/IpaEngine/actions/runs/52161092096) passed staging, firmware index and profile checks, fwprep, slim, keyboard, trace, updater, build and APK verification. Downloaded the [artifact](https://github.com/wenli767/IpaEngine/actions/runs/52161092096/artifacts/17996830717), checked both SHA-256 digests and ZIP integrity, and matched the packaged profile and index to source. The updater points to `wenli767/IpaEngine`. Version `0.3.2-test.64e493f` (103015) shares package `dev.wenli767.ipaengine.experimental` and signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` with [0.3.1](https://github.com/wenli767/IpaEngine/actions/runs/52149701411) (103014). APK SHA-256 is `9f5bc456225cc5863bb843fc015a78f85d580ca382294bf9ff336f59cb984c25`.

## One next action

Update the existing experimental app in place. Keep the login and cache. On unmetered Wi-Fi enable **Settings → Preload iOS files** before opening Frenzy, leave Record logs off, let the initial downloads finish and try a new screen. If it stalls, use **Settings → Share logs** promptly. Compare foreground, input and prefetch timing before tuning more regions.
