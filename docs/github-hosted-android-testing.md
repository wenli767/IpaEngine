# GitHub-hosted Android testing for IPAEngine

**Purpose:** Test IPAEngine on a disposable, native ARM64 Android environment in GitHub Actions without repeatedly downloading or reinstalling iOS. This is a CI test harness, **not** an always-running Android machine or a substitute for Galaxy S20 acceptance testing.

## Automation coverage

The [second account’s hosted testing history](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md#13-cloud--autonomous-android-testing-attempted-paths) gives a zero-cost target for automated installation, navigation, capture and retest. Distinguish these stages before claiming a working unattended run.

- The x86 emulator with ARM translation reached setup UI. The early ARM64 Redroid 0.3.22 test used the launcher after an internal activity refused direct launch. Download iOS showed no visible progress for ~25 minutes in that capture. The summary estimates ~1.5 GiB transfer and ~3 GiB space for `fwprep net-install`, subject to firmware/profile. The 50 GiB figure is unsupported for the [streamed installer](lazy-store.md).
- The later official 0.3.0 harness below reached an installed guest and cached Android/iOS state. That checkpoint supersedes the earlier setup-only limitation for its own baseline. It does not establish installed Frenzy or playable Tiny You in the hosted environment.
- Unattended navigation through actual gameplay, synchronized incident evidence and a verified improvement loop remain open. A spare S9 and private wireless access were suggestions only. No personal-device access is implied. Device-specific graphics and thermal results require comparable physical hardware.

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

## Evidence collection and review

This CI test is an **evidence collector**, not an automated judge of game playability. After attempting to launch Highway Afterglow and sending basic inputs, it captures screenshots and UI hierarchy at approximately **20, 60 and 70 seconds**, Android `logcat`, bounded **post-launch iOS guest logs** (`guest-after-game-launch.txt`), and other activity/performance diagnostics. It checks that the essential screenshots and logs were actually captured, but does **not** score pixels or guess whether gameplay is working.

- `result=EVIDENCE_CAPTURED_REVIEW_REQUIRED` means the launch was attempted and evidence was collected; it does **not** mean the game rendered or ran correctly.
- If essential screenshots or logs are missing, the job fails with `result=BLOCKED_EVIDENCE_CAPTURE_MISSING`. Other infrastructure and installation failures continue to block.
- The workflow uploads a **small focused evidence artifact immediately after the Android test**, before checkpoint compression or cache saving. It includes the result summary, guest launch/board diagnostics, post-launch guest and Android logs, and launch screenshots. **Full diagnostic files are uploaded separately only when a test step fails.** The large Android/iOS checkpoint is saved independently afterward and is not included in the evidence ZIP. Inspect the screenshots and guest logs together to identify the actual launch blocker.

The historical [run 52807703316](https://github.com/wenli767/IpaEngine/actions/runs/52807703316) showed **Starting…** at 60 and 70 seconds despite a green badge. That is why game acceptance must be decided by evidence review, not workflow success.

## UI navigation catalogue

The [version-specific UI catalogue](hosted-android-ui-catalog.md) is grounded in observed Android screenshots and accessibility hierarchy, not guesses from source code. The hosted harness uses the already-verified v0.3.0 settings/menu map without re-exploring it on routine runs. Set `capture_ui_catalog=true` only when mapping a changed UI; that pass saves screenshot/XML pairs and a per-run `ui-catalog.md`. Normal runs capture only the app launch and diagnostic evidence. Navigation uses UI hierarchy; unknown screens are saved for screenshot review instead of guessed taps. Catalogue passes never change preferences or installed apps.

## Evidence-driven development loop

Use this loop for IPAEngine compatibility and performance work, including but not limited to this hosted test. **Do not implement speculative fixes when existing evidence can be investigated first.**

1. **Inspect existing evidence first.** Reuse the latest relevant IPAEngine/iOS guest logs, Android `logcat`, screenshots and UI hierarchy. Identify the exact build, environment, failed operation and observed outcome. Avoid repeating an unchanged test.
2. **Trace the cause in source.** Follow the blocked operation through its caller, producer, consumer and required service or file. Compare upstream and known-working references. Separate confirmed defects from coincidental errors and hypotheses.
3. **Make the smallest justified change.** Work on an isolated branch; keep unrelated code untouched and the change reversible where practical. If the evidence is insufficient, add only the focused diagnostic needed to distinguish causes—not a speculative fix.
4. **Run a targeted comparison.** Reuse the preserved ARM64 Android/iOS installation and [UI catalogue](hosted-android-ui-catalog.md) when this environment reproduces the issue. Capture the same post-launch logs and screenshots before and after, and inspect the actual behavior. GitHub Actions success can mean **evidence collected**, not **game playable**.
5. **Verify and hand off.** State whether the specific blocker disappeared, what remains unverified, the exact source commit and evidence run, and **one next action** in [`PENDING.md`](../PENDING.md). If the problem persists, investigate the new evidence before another change. Build and deliver a signed APK only when source/hosted tests cannot answer a device-specific question or an APK is otherwise needed; preserve package/signature and update compatibility. GPU behavior, performance and real gameplay still require physical S20 acceptance.

**Division of work:** the agent investigates, implements and reviews evidence; GitHub runs repeatable tests and preserves state; the owner sets priorities and provides real-device verification when necessary. Do not add new controllers or instrumentation unless a demonstrated gap requires them.

## Running it

1. Go to [Actions](https://github.com/wenli767/IpaEngine/actions), select **IPAEngine ARM64 preserved v0.3 test**, then **Run workflow** on `work/free-arm64-game-staging`. Normal documentation commits on `main` do not launch this test.
2. For an ordinary retest, leave **`bootstrap=false`** and omit update fields. Set `bootstrap=true` **only** when a fresh first-time initialization is intentionally authorized and no usable checkpoint exists.
3. To test an in-place replacement of the installed baseline, supply both **`update_apk_url`** and its exact lowercase 64-character **`update_sha256`**. First verify matching package and signing certificate; do not use a separate-package fork build.
4. Open the resulting Actions run as soon as the **Upload immediate focused diagnostic evidence** step finishes; its `ipaengine-v03-highway-test-evidence` artifact is available before checkpoint saving completes. Review `capabilities.txt`, game screenshots, `guest-launch-boundary.txt`, `guest-after-game-launch.txt`, and `game-run-logcat.txt`. On failed tests, `ipaengine-v03-highway-failure-details` contains additional traces. Set `capture_ui_catalog=true` only when the settings/menu UI needs remapping. Evidence artifacts have **7-day** retention.

The companion **IPAEngine ARM64 game harness syntax verification** workflow checks shell syntax only; its success says nothing about Android or the game.

## Verified checkpoint and limitations (December 30, 2026)

- **CPU-mode guest launch:** [run 52832005061](https://github.com/wenli767/IpaEngine/actions/runs/52832005061) repaired the prior checkpoint's damaged IPAEngine-owned guest binaries, reached the installed Highway Afterglow app scene (`ipa-board.log: contentState 2`), but at 70 s still displayed blank purple instead of playable WebGL content. The targeted [evidence ZIP](https://github.com/wenli767/IpaEngine/actions/runs/52832005061/artifacts/18273583982) was available before the Android checkpoint completed.
- **GPU capability tested, not assumed:** [run 52835929729](https://github.com/wenli767/IpaEngine/actions/runs/52835929729) deliberately removed the development `no-gpu` marker for a single restored run, using only IPAEngine's built-in GPU host. [Evidence artifact](https://github.com/wenli767/IpaEngine/actions/runs/52835929729/artifacts/18277045255): `gpu-host.log` reports **SwiftShader Vulkan 1.2 rejected** (including through the built-in 1.3 adapter) for missing buffer device addresses, shaderInt64, descriptor indexing/update-after-bind, and minimum compute workgroup sizes. Turnip enumerated no physical device. Its screenshot shows IPAEngine's **GPU REFUSED** screen, not gameplay. The trial restored the CPU-mode marker on exit and the checkpoint completed. The temporary trial code was reverted after collecting evidence.
- **Acceptance boundary:** the preserved free Redroid runner remains useful for Android UI and CPU-only iOS boot testing. This particular Highway Afterglow IPA uses Three.js WebGL and **cannot be considered playable in the current software Vulkan environment**. Do not weaken the GPU feature floor or repeatedly retry the same unsupported renderer. The next practical test requires a compatible GPU-capable Android host or an independently validated Android software Vulkan implementation. This hosted baseline is not an S20 GPU acceptance test.

Use the [investigation index](investigation/INDEX.md) for physical S20 findings. For the fork's broader release/device-testing handoff, see [`PENDING.md`](../PENDING.md). Keep this guide limited to the hosted Android harness and its operational evidence.
