# GitHub-hosted Android testing for IPAEngine

**Purpose:** Test IPAEngine on a disposable, native ARM64 Android environment in GitHub Actions without repeatedly downloading or reinstalling iOS. This is a CI test harness, **not** an always-running Android machine or a substitute for Galaxy S20 acceptance testing.

## Canonical implementation

- **Branch:** [`work/free-arm64-game-staging`](https://github.com/wenli767/IpaEngine/tree/work/free-arm64-game-staging). Keep changes to the harness on this branch until deliberately integrated elsewhere.
- **Workflow:** [`.github/workflows/arm64-staging-syntax.yml`](https://github.com/wenli767/IpaEngine/blob/work/free-arm64-game-staging/.github/workflows/arm64-staging-syntax.yml), **IPAEngine ARM64 preserved v0.3 test**.
- **Harness:** [`tools/ci/ipaengine-native-arm64-game.sh`](https://github.com/wenli767/IpaEngine/blob/work/free-arm64-game-staging/tools/ci/ipaengine-native-arm64-game.sh).
- **Runtime:** GitHub-hosted `ubuntu-24.04-arm` runner, privileged ARM64 Redroid Android 13 container, local ADB, Android `/data` bind-mounted from runner storage.
- **Baseline:** Official upstream IPAEngine **v0.3.0**, package `ma7moud3ly.ipaengine`, installed only on an explicitly authorized first bootstrap. This is **not** our fork's signed v0.3.20 build.
- **Test app:** Public, unsigned, offline **Highway Afterglow** iOS IPA from the pinned URL and SHA-256 in the harness. No account or personal phone is needed.

## State persistence and test flow

Each Actions runner is temporary. At the start of a run, `actions/cache/restore` retrieves `ipaengine-arm64-v03-*` state; sparse-aware extraction restores `redroid-data`. Redroid then mounts it as Android `/data`, so prior IPAEngine/iOS files and imported apps can survive **between** runs. The harness checks an iOS-ready marker **and** the real `ios.index.gz` and `root/sbin/launchd` files inside Android before trusting a restored checkpoint.

A first-time bootstrap downloads and SHA-256-verifies the exact upstream v0.3.0 APK, installs it, completes IPAEngine's iOS setup, and creates the ready marker only after checking installation. Restored runs skip reinstalling the base APK and iOS. Optional APK updates use `adb install -r`; package name and signing certificate **must** match the installed baseline, or the update fails. A fork APK with a different package or signer cannot be installed over this baseline. No data wipe or automatic re-bootstrap is permitted on a cache miss.

The harness uses IPAEngine's existing development-only `no-gpu` CPU-rendering option because this Redroid environment lacks the compatible physical GPU required for representative graphics testing. It imports or reuses Highway Afterglow, waits for an actionable installed-app entry (not just an installer progress label), attempts launch and touch inputs, and captures evidence. The workflow stops Android, saves an updated sparse-aware checkpoint when state is valid, and uploads bounded screenshots and logs **without publishing Android `/data`**.

**Persistence is best-effort, not permanent:** Actions cache can expire or be evicted. A missing/invalid checkpoint must be reported as a blocker; do not silently reinstall the full environment. A cache is not a hosted continuously running VM.

## Game-frame evidence gate

The harness now captures raw Android screen samples alongside PNGs at approximately **60 and 70 seconds after game launch**. [`tools/ci/check-game-frames.py`](https://github.com/wenli767/IpaEngine/blob/work/free-arm64-game-staging/tools/ci/check-game-frames.py) uses only Python's standard library to reject tiny splash icons, largely empty screens and motion confined to a loading indicator. It requires at least **15% colored scene coverage in both samples** and **8% of sampled viewport pixels changing**. These are conservative heuristics, not a game-provided ready signal or proof of playable 3D rendering.

- If frame evidence is insufficient or cannot be read, the Android test job **fails** with `result=BLOCKED_GAME_FRAME_NOT_CONFIRMED`; this is not hidden by successful setup, input attempts or checkpoint saving.
- If the gate sees a substantial changing scene, it reports `result=GAME_SCENE_ACTIVITY_CANDIDATE_REVIEW_REQUIRED`. A green run at this stage still **requires screenshot/guest-log review** before calling the game playable.
- On **both** paths, the harness captures `game-frame-evidence.txt`, `guest-after-game-launch.txt` (bounded iOS-side tail logs collected after the launch attempt), Android logcat, screenshots and UI snapshots. Raw uncompressed screencaps are discarded; cached Android state can still be saved after a failed gameplay gate.

The original [run 52807703316](https://github.com/wenli767/IpaEngine/actions/runs/52807703316) predates this gate and displayed the unchanged **Starting…** screen at 60 and 70 seconds despite its green badge. Its screenshots were locally checked with the new verifier: scene-color fractions approximately **3.3%** and changed viewport approximately **0.2%**, so this known false-positive case is rejected.

## Running it

1. Go to [Actions](https://github.com/wenli767/IpaEngine/actions), select **IPAEngine ARM64 preserved v0.3 test**, then **Run workflow** on `work/free-arm64-game-staging`. Normal documentation commits on `main` do not launch this test.
2. For an ordinary retest, leave **`bootstrap=false`** and omit update fields. Set `bootstrap=true` **only** when a fresh first-time initialization is intentionally authorized and no usable checkpoint exists.
3. To test an in-place replacement of the installed baseline, supply both **`update_apk_url`** and its exact lowercase 64-character **`update_sha256`**. First verify matching package and signing certificate; do not use a separate-package fork build.
4. Open the resulting Actions run and download the `ipaengine-v03-highway-test-evidence` artifact. Review `capabilities.txt`, captured UI screenshots/XML, `guest-debug-logs.txt`, Android `logcat`, and the workflow step summary. Evidence artifacts have a **7-day** retention setting.

The companion **IPAEngine ARM64 game harness syntax verification** workflow checks shell syntax only; its success says nothing about Android or the game.

## Verified checkpoint and limitations (December 30, 2026)

- [Run 52807703316](https://github.com/wenli767/IpaEngine/actions/runs/52807703316) completed **successfully** on commit [`12163f7`](https://github.com/wenli767/IpaEngine/commit/12163f7c848a13274c7385658a7e2b5837c46ed8). The workflow reported success for restoration, Android test step, checkpoint save, and evidence upload.
- The historical harness wrote `result=GAME_OPENED_AND_INPUT_EXERCISED_VISUAL_REVIEW_REQUIRED` after attempted inputs. The new frame gate replaces that false-positive status; its positive candidate result still does **not** demonstrate playable 3D graphics, speed, audio, or parity with an Adreno-equipped phone.
- Earlier staging iterations had bootstrap, sparse-restore, and guest app installation issues. The code deliberately blocks on incomplete restored iOS state and avoids confusing installer progress with a completed game install. See branch history and run artifacts for historical failures; do not treat them as current device results.
- **Next testing action:** inspect the first enforced-gate run's post-launch guest diagnostics and screenshots; fix the actual app-launch blocker rather than declaring success from an Actions badge. Do not assume compatibility with the fork's separately signed APK.

For the fork's broader release/device-testing handoff, see [`PENDING.md`](../PENDING.md). Keep this guide limited to the hosted Android harness and its operational evidence.
