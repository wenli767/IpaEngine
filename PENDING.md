# IPAEngine performance handoff

**December 27, 2026** · Active branch [work/v0.3.3-performance](https://github.com/wenli767/IpaEngine/tree/work/v0.3.3-performance). [d9b91f6](https://github.com/wenli767/IpaEngine/commit/d9b91f6b0fb80c64c1cdddf2dea09de8f6c664d2) adds iDroid's optional performance switch to IPAEngine Settings, places the download indicator under it and reports overlay selection and last guest display mode in ordinary log exports. The keyboard workaround, preload experiment and iDroid 0.11.0 pin (`4dd8a9a`) remain in place. No published release or tag.

## Device evidence

Frenzy reached a persistent login after restarting past a stall at the final verification digit. That stall was not captured. The latest test on the Galaxy S20 SM-G981U1 (Snapdragon 865, Android 13) ran 0.3.2-test.64e493f against an iOS 27.2.1 (24B156) source with Standard keyboard, keyboard tracing off and preload on.

Preload completed in around 3 seconds. The earlier session still had 3,690 on-demand fills. In the final recorded session the board reached content state 2 after 2.254 seconds. Ten additional fills overlapped 1.008 seconds of the next 147.894 seconds. A stretch near 7 delivered FPS coincided with input and no completed store activity. Recording produced a 65 MB kernel log. The cause of the slowdown is unresolved. See [measurements and the 0.12 migration check](docs/frenzy-compatibility-notes.md#s20-repeat-with-preload-enabled).

## Test build

[Download v0.3.3 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52172533351/artifacts/18001021802). Sign in to GitHub and extract the APK from the ZIP. [Run 52172533351](https://github.com/wenli767/IpaEngine/actions/runs/52172533351) passed staging, the firmware profile check, fwprep, slim, keyboard, trace, updater, build and APK verification. Both downloaded checksums, archive integrity, packaged profile, index, updater target `wenli767/IpaEngine` and overlay code markers were verified. The switch and badge placement await a device test.

Version `0.3.3-test.d9b91f6` (103016) shares package `dev.wenli767.ipaengine.experimental` and certificate SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` with [0.3.2](https://github.com/wenli767/IpaEngine/actions/runs/52161092096) (103015). APK SHA-256 is `747fb9fd7bdb2f250be62ff387d93f87aac605b906fc502707206e758a31d754`.

## One next action

Update in place with the login and cache intact. Enable **Settings → Performance overlay**, keep preload on and leave Record logs off. Use Fast (2×) for the performance trial. Repeat a slow scroll on a previously loaded screen and observe delivered FPS during motion. If it still stutters, use ordinary Settings → Share logs immediately. Compare actual display mode, frame intervals and fetch activity before changing runtime.
