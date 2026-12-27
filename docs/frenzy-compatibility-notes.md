# Frenzy compatibility investigation (IpaEngine and iDroid)

**Recorded:** 2026-12-24; updated December 27, 2026. **Status:** The owner reached a logged-in session with the keyboard workaround on experimental 0.3.1. Investigating long delays and a later period of unresponsiveness. See [post-login performance](#s20-performance-after-login).

This is a troubleshooting record from hands-on tests, not a claim that the listed problems have been fixed in this repository. Separate **observations**, **upstream fixes**, and **possible causes** below.

## Test environment

- **iOS app:** Frenzy – friends only, version **1.117.0** (decrypted IPA).
- **Bundle ID:** `com.fireapps.marquis.YapExperience`.
- **Observed guest application process:** `AppProduction`.
- **IpaEngine host:** Samsung Galaxy S20, Snapdragon 865, Android 13.
- **IpaEngine builds tested:** **v0.1.0** and the official upstream **v0.2.0** release.
- **Comparison:** Full **iDroid** was subsequently run on Android with the same app. The exact device and installed iDroid build were not independently reconfirmed for that test.

**Repository state:** This fork originally pointed to commit `858da02a13c46376c589b3934aad77fd77b29bd2`, which predated upstream v0.2.0. On 2026-12-24, the official **v0.2.0 source** was merged into the fork, preserving this troubleshooting document. That brings in the upstream `F_PREALLOCATE` implementation; it does **not** mean Frenzy now works end-to-end.

## Outcomes by runtime

| Runtime | Observed result | Interpretation |
| --- | --- | --- |
| **IpaEngine v0.1.0** | Frenzy launched and FrontBoard reported scene content state 2, but the visible app area stayed blank/white. | Launch progressed; UI never rendered usefully. |
| **IpaEngine v0.2.0 (upstream release)** | Frenzy displayed its introductory **Flash Warning / Tap to Continue** screen. Tapping registered (haptic feedback) but did not advance. | Major improvement over the white screen, **not** a functioning app. No application crash was confirmed. |
| **IpaEngine v0.3.0 (official upstream, owner report December 27)** | Frenzy advances past Continue into phone-number entry, but the iOS keyboard disappears while entering the number. | Progress over v0.2.x. The recording shows repeated microphone-symbol lookups on the app thread. The trigger is still unknown. |
| **Full iDroid** | Frenzy launched, accepted a phone number, and advanced to an SMS verification-code screen; **Resend Code** was available. No code was confirmed received at the time of testing. | iDroid got farther through the app flow than IpaEngine. Account creation/login was **not** established. |

In the iDroid test, Safari successfully loaded `https://example.com`, establishing **general outbound networking**. That does not prove that Frenzy's verification request reached its backend. A missing SMS may have been filtered as spam, but this was **not confirmed**.

## Official v0.3.0 — Continue advances, phone-number keyboard disappears

**Source verified:** [Official release v0.3.0](https://github.com/Ma7moud3ly/IpaEngine/releases/tag/v0.3.0), published December 27, 2026, at commit `70960304e824a29070440e5e31af3fe80ae77698`; exact source mirror in our fork [`upstream/v0.3.0`](https://github.com/wenli767/IpaEngine/tree/upstream/v0.3.0) and [draft integration PR #5](https://github.com/wenli767/IpaEngine/pull/5). The official release adds stored-in-app video/audio playback and prefetches number-keypad resources earlier on Wi-Fi. Those are plausible contributing changes but **cannot be identified as causes** without logs or a controlled test.

**Owner-observed:** Frenzy now advances beyond the older Continue screen, reaches phone number entry, then the keyboard disappears while the number is being entered. Whether it disappears immediately upon focus, after digits, on validation, during iOS asset fetching, or because the InputUI process or app loses focus has **not been established**. Do not record or share the actual phone number in repo issues/docs.

**Earlier diagnostic request (completed below):** Official v0.3 includes [per-app Record logs](https://github.com/Ma7moud3ly/IpaEngine/blob/v0.3.0/docs/logging.md): Home → Frenzy menu (⋮) → Record logs → Record, reproduce the keyboard disappearance, then Stop and share. Analyze the resulting **private** ZIP for `AppProduction` and InputUI process state/crashes, KeyboardArbiter and BackBoard/scene focus, keyboard-layout asset fetch and any app-emitted errors around first disappearance. The log may not directly expose input focus and can include request contents; retain privately and disclose only redacted conclusions. No patch or APK rebuild is supported yet.

**Integration:** The v0.3 source copy is **not** an update-compatible experimental fork APK. Existing experimental branches and [v0.2.4 service-manager plan](../docs/v0.2.4-implementation-plan.md) are preserved separately and should be rebased/reconciled only after a verified baseline. Preserve iOS data.

## Official v0.3.0 — private Dec 27 11:38 keyboard recording reviewed

**Source:** owner's private `idroid-logs-20261227-113831-…zip` (not committed). `device.txt` confirms **iDroid/IpaEngine 0.3.0**, Galaxy S20 / Android 13 and per-app recording for Frenzy. Recording includes `--only AppProduction,YapExperience`, **not InputUI**. Capture approximately **11:37:38–11:38:30 CST**, exported after leaving Frenzy.

**Confirmed:**
- `ipa-board.log` launches its keyboard arbiter and reports **`keys go to pid 45 ... yes`** (Frenzy's `AppProduction`); app reaches scene content state **2**. The guest trace has XPC communication with **`com.apple.UIKit.KeyboardManagement.hosted`** and an **`InputUI.keyboard` KeyboardInputScene** identity. This proves initial keyboard arbitration/scene communication, **not that the keyboard stayed visible or input events were correctly applied**.
- Android `MainActivity` retained window focus between **11:37:37.807** and **11:38:28.585**, the latter coinciding with navigating back to the Home screen. Several host touch pairs occurred in the meantime. No clear `AppProduction` process exit or included crash report.
- `store.log` reports the new **keyboard** prefetch completed with **23 ranges, 2 batches, 0 failed**; the `store-fetch.log` was last written at about **11:21**, before this session. No current-session keyboard resource-fetch failure is demonstrated. Earlier unrelated lazy-store failures exist, so this is not proof that every needed keyboard asset is present.
- An unattributed `AppProduction` **`XPC connection invalidated`** message appeared at **11:38:15**. The connection target is not named; **cannot link it to keyboard teardown**. Other preexisting CoreTelephony, Core ML/IOSurface and appearance warnings occur but have no proven keyboard causal link.

**Critical visibility gaps:** `ikernel.log` was **71,364,353 bytes** in the original; its ZIP export contains first 16 MiB plus last 32 MiB with the explicit marker **`[21032705 of 71364353 bytes are left out here]`**. That **21,032,705-byte middle hole may contain the moment the keyboard disappears**. More importantly, the official per-app `Record logs` option traces `AppProduction,YapExperience` only, and therefore cannot directly reveal whether `InputUI` crashed, was killed under the Android child-process limit, or lost its hosted scene. No actual keyboard failure timestamp is independently established.

**Initial instrumentation decision (superseded by the follow-up below):** Do **not** blame missing `profiled`, the phone-network errors, missing keyboard assets, or the single unidentified XPC invalidation. Next trace should cover **InputUI process launch/exit plus keyboard-host scene/focus lifetime**, alongside a low-volume `AppProduction` milestone. Avoid another 70 MB full-app syscall capture: use targeted event-based instrumentation or a short, capped process/scene capture with no middle gap. Preserve the official v0.3 install/data, avoid public raw ZIP upload, and verify the **real** disappearance on-device before claiming any fix. The current v0.2.4 service-manager planning branch remains deferred.

## Dec 27 follow-up on the S20 keyboard

The surviving tail after the gap has **78,413** path lookups for twelve variants of the `mic` image in `CoreGlyphsPriority.bundle`. Each is followed on the app’s initial thread by a `faccessat` result of ENOENT. This accounts for 78,413 of 119,000 logged calls on that thread in the tail. Between the guest log messages at 11:38:15.959 and 11:38:28.128 alone there are 60,288 probes. The loop continues to the end of the capture. The board timed out waiting for Back. A missing individual PNG can be normal when iOS uses compiled asset catalogs. The repeated work is the strongest clue. The omitted middle prevents establishing what started it.

The pinned iDroid source describes an availability retry loop in Spotlight without `assistantd` and keeps `corespeechd` for dictation clients. IPAEngine app mode removes both. Frenzy’s log does not establish the same cause. There is no evidence that replacing icons, changing Android IMEs, granting microphone access or downloading speech models is required.

**Experimental build** [76325f5](https://github.com/wenli767/IpaEngine/commit/76325f5bcc33c6de41baa171779e80742b80619b) uses official v0.3.0 with pinned iDroid v0.11.0. This branch keeps the official app-mode baseline and does not include the old v0.2.x service controls. The deferred service-manager work remains on its own branch.

1. In IpaEngine Experimental, choose Frenzy → ⋮ → Keyboard options → Number pad → Restart iOS and open. The choice applies to all iOS apps until changed. Save unsaved work before restarting. Tap the number field, open **123**, enter digits and verify Backspace. Hide the keypad to reach Continue. Reaching the SMS screen and receiving a code are separate outcomes. Never share numbers or codes.
2. This mode declares a keyboard at boot and reconnects through iDroid’s normal external keyboard channel. It sends only individual key presses and releases. A real keyboard in the last slot has priority. The numeric layout is for digits, plus on a US layout, and Backspace. Choose **Standard iOS keyboard** to restore normal input.
3. The independent **iOS keyboard + speech services** mode keeps just the two additional jobs on demand. Selecting another mode rebuilds from the original launchd cache. Downloading speech models remains off. This option can cost additional memory and processes.
4. For a targeted comparison, enable the optional keyboard log in the same dialog before launch. Leave per-app Record logs off. Use Settings → Share logs before restarting and keep the ZIP private. Guest keyboard notifications in `ipa-board.log` are capped and can coalesce. The kernel’s `K` markers in `ikernel.log` report selected process execs and normal exit hooks plus six thresholds for one mic image variant per process image. Kernel times are monotonic milliseconds. Board times use a shortened wall clock. Abrupt host kills can omit exit markers. The option records no typed text. Other logs in the ZIP may contain private data.

## S20 performance after login

December 27, 2026. The owner reported the keyboard workaround succeeded and entry of the last code digit appeared to hang. Frenzy was signed in after restarting. The 12:28:58 CST private export confirms `0.3.1-test.76325f5`, Galaxy S20 SM-G981U1, Android 13, an iOS 27.2.1 (24B156) firmware source, Standard keyboard selected, keyboard trace off, and per-app recording on. It covers the restart. The mode used during verification and the cause of the earlier hang cannot be inferred from this recording.

| Interval (CST) | Evidence |
| --- | --- |
| 12:21:53.259 to 12:24:04.593 | The board requested foreground and then reported content state 2 after 131.334 s. Completed on-demand iOS file requests overlapped 130.606 s of that interval. One 16 KiB request took 116.816 s. |
| 12:21:48 to 12:28:58 | 298 distinct completed requests wrote 11,262,706 bytes into the root. 54 took over a second. Their combined time with overlaps removed was 279.880 s. No request was tagged as prefetch. |
| 12:27:10 to 12:27:52 | Touch up at 12:27:10.270. Six long reads of iOS shared-cache pages between 12:27:10.358 and 12:27:51.740. Main-thread API log messages bracketed the burst at 12:27:10.303 and 12:27:51.840. |
| 12:28:05 to 12:28:58 | Last completed fetch at 12:28:05.523. The initial app thread stopped producing recorded calls before 12:28:12.837. Android received four further taps after 12:28:45, then the guest did not answer Back. The log cannot distinguish an unfinished fetch, blocked thread or other stall. |

**Method and limits.** For each completed `store-fetch.log` row, subtract its duration from the completion time, clip to the observation interval and merge overlaps. These durations cover file preparation, waiting and network work. They do not directly measure frozen UI time or network latency. The store records successful fills and retains them in the guest root. A timeout appears before the latest store startup in the cumulative log. Its exact session is uncertain. No particular network provider is implicated.

GPU output briefly reached 59 frames in 1.01 s and the reported display intervals recorded zero dropped frames or release waits. Sparse frames can include idle time. No sustained GPU bottleneck is established. The kernel trace grew to 60,298,389 bytes and its export omitted 9,966,741 bytes. The earlier microphone lookup loop is absent from the surviving sections. Use a warm run without per-app recording as the control. Normal Settings → Share logs includes store, GPU and board logs.

### Repeat with recording off

The second December 27 export has the same S20, experimental 0.3.1 build, Standard keyboard and trace setting. No recorded app is selected. The kernel log is 2,196 bytes. The store history retains the earlier session. Filtering by completion time yields 271 new, distinct file ranges, with no exact path, offset and length repeated from that history. They filled 5,029,888 bytes in the root. The compressed network transfer size is unknown.

| Interval | Measured overlap with completed iOS file requests |
| --- | --- |
| Foreground request to content state 2 | 37.682 s of 39.170 s. Two 16 KiB reads of the read-only dyld shared cache took 10.490 s and 27.192 s. First content came about 70% sooner than in the recorded run. Cache state and recording both changed. |
| Content state 2 until Android focus loss | 75.576 s of 79.224 s. All nine Android tap releases and the unanswered Back request fell within two consecutive 64 KiB Apple Color Emoji font reads lasting 44.545 s and 32.784 s. The second read finished after focus loss. |
| Focus loss to runtime shutdown | 263 completions, including a third 33.768 s font read and 257 shared-cache reads. Treat this time separately from foreground latency. |

No new connection timeout is established by the cumulative store error log. The display reported no dropped frames or waits for release. Sparse output also occurs while idle. There is no guest thread trace for these taps. The store can block a caller on a missing page, but overlap alone cannot prove the entire UI froze for that duration. This run cannot explain the earlier verification hang.

### Optional preload trial

[Experimental 0.3.2 source](https://github.com/wenli767/IpaEngine/commit/64e493f59fe800c6f74bf7a13ec023f2d5d470d0) adds **Settings → Preload iOS files**. Off by default. When selected, the phone's standard IPSW store requests the interaction profile at its next start on an unmetered network with at least 256 MiB free. This is a start-time check. A later network change does not cancel work in progress. The normal store handles missing pieces and foreground requests. Switching off skips subsequent preloads and retains cached files.

The profile covers the first 32 MiB each of the emoji font and the read-only shared-cache file ending in `.26.dyldreadonly`. The 1 MiB entries let the store skip whole completed regions on restart. This is a 64 MiB ceiling on targeted root data. Compressed segment transfers, retries and the separate IPSW cache have different sizes. The APK contains only range metadata for this feature.

All nine requests overlapping the second foreground interval and 19 of 298 in the earlier session fit the profile. That accounts for 113.258 s and 104.194 s respectively of overlapping store activity. These are retrospective matches, **not estimated savings**. Completed ranges are already cached. Benefits depend on future nearby misses, available bandwidth and how soon the background work finishes. Other files, including shared-cache pages in other subfiles, remain on demand. An initial preload may compete for bandwidth.

For an on-device trial, keep the existing login, cache, keyboard and graphics settings. Enable the option on unmetered Wi-Fi. Open Frenzy and let the initial download finish, then navigate normally, including opening a screen with new content. If delays recur, share the ordinary logs immediately. Look for `store: ahead: interaction`, tagged prefetch fills, completion or failures and any remaining on-demand reads across foreground and input intervals. No new prefetch fills are needed if the regions are already present. A faster repeat by itself cannot separate the profile's effect from caching.

### S20 repeat with preload enabled

The December 27, 2026 export from 0.3.2-test.64e493f on the same S20 includes an earlier foreground session and a later recorded run. Preload was selected, the keyboard was Standard and keyboard tracing was off. The owner still saw downloads and sluggish interaction. Distinguish the cumulative store history from the board and GPU logs, which cover only the final run.

- **Earlier session.** The interaction preload filled 58 ranges (44,974,080 root bytes) in about three seconds with zero failed batches. The store reported 26.7 MB downloaded. Beyond prefetch, 3,690 on-demand fills overlapped 28.847 s in 215.509 s of Android foreground time. Further iOS files are loaded when used, including other shared-cache files. A completed preload does not guarantee offline operation.
- **Final run.** The foreground request to content state 2 took 2.254 s with no completed fetch overlapping it. After that, ten 16 KiB fills spanned 1.008 s of 147.894 s before focus loss. The longest was 610 ms. Several runs have warmed the cache, so the change from 39.170 s cannot be assigned to preload alone.
- **Frame delivery.** Turnip was active with 60 Hz refresh. One stretch delivered 3,355 frames in 55.62 s. Seven consecutive reporting windows around interaction delivered only 53 frames in 7.73 s (6.9 FPS), with no corresponding completed store activity. Times are approximate from accumulating the rounded display intervals and checking nearby timestamped GPU messages against Android input. The relay reported no drops or waits for release. Delivery can fall on static screens and is distinct from presentation or input latency. No sustained GPU saturation or unique cause is established.
- **Recording.** Per-app trap and path logging was active in the last run. The kernel log reached 65,450,637 bytes. Its cost is unmeasured. Use normal Share logs without Record logs to assess interactive performance. Compare active scrolling with the overlay visible and leave the existing cache intact.

### Performance overlay and runtime choice

[0.3.3 source](https://github.com/wenli767/IpaEngine/commit/d9b91f6b0fb80c64c1cdddf2dea09de8f6c664d2) exposes iDroid's built-in **Settings → Performance overlay** switch, off by default. The top line includes delivered FPS, display mode and rendering path. The second includes the guest request and link and panel state. The download badge uses the overlay's measured bottom edge. Normal log exports include overlay selection and the kernel's last guest display mode so the active scale can be checked after a restart. No change to scheduling, resolution defaults or preload scope.

With the same logical layout, **Graphics → Fast (2×)** draws 4/9 as many guest pixels as Sharp (3×) at the cost of sharpness. Apply it on the next iOS start. The prior export lists the display marker size but omits its contents. Avoid assuming that 3× is in use.

[iDroid 0.12.0](https://github.com/tiann/iDroid/releases/tag/v0.12.0) includes scheduling, buffer sharing, frame pacing and GPU release changes worth benchmarking. It does not replace this fork's on-demand store. A read-only three-way merge check against the 0.11.0 base found changes in 37 of 52 overridden upstream files and text conflicts in 18, including guest startup, input, rendering and firmware preparation. This check used the unmodified upstream tags and the fork's 0.3.3 overrides. No 0.12 runtime was built or measured on this S20. Keep any migration separate from the current test.

### S20 3D/GPU investigation — v0.3.3 (December 27, 2026)

**Sources kept private:** v0.3.3 `15:31:15 CST` ordinary log ZIP and screen recording, plus a **separate** approximately 78.3 s Android System Tracing/Perfetto recording started around `16:07:53 CST`. These are different sessions; never align their events as if simultaneous. The trace cannot identify when the owner was actively moving the Frenzy camera without a synchronized screen recording. The frame counter is **GPU-host frames delivered**, not the game's changed-pixel or on-screen FPS.

- **Actual device mode:** `0.3.3-test.d9b91f6`, Samsung SM-G981U1 (SM8250/Adreno 650, Android 13), guest `780x1568@2`, Turnip/Freedreno. The system Adreno Vulkan driver was refused by metal2vulkan's minimum-version check; Turnip was accepted. `gpu-host.log`: `the frame hint: the power HAL has no hint sessions (preferred rate -1)`. An upstream guest-workload performance-hint improvement is therefore unlikely to help *via ADPF on this device*.
- **15:31 log:** The display path mostly delivered ~60 fps but had adjacent periods of approximately **5, 15, 15, 11, 7 and 2 fps**, with **0 reported dropped frames and 0 waits for buffer release**. The two 60 s `reims-vgpu: passes over` windows reported **7.93 s** then **12.62 s** total accumulated GPU execution time. These are **not per-frame latency or GPU-utilization measurements**; the higher barrier/restart counts do not prove GPU saturation. Three pipeline-create responses exceeded 16 ms; the maximum was ~276 ms, which may explain individual compilation hitches but not sustained sluggishness without timing correlation.
- **16:07 trace:** Across 78.28 s, emulated guest processes used ~244 CPU-seconds in total; `AppProduction` ~92 CPU-seconds (main thread ~67 s), `com.apple.WebKit` ~90 CPU-seconds (main thread ~61 s). There was a long window around seconds **5–30** with almost no `gpu-host` `queueBuffer` submissions and ~2.6–3.1 guest CPU cores active; around seconds **45–78**, submissions resumed close to 60/s. The Adreno GPU-frequency events mostly recorded **0 (idle)** or **305 MHz**, with brief elevations up to **587 MHz**. The absence of submissions could mean a static/obscured screen or a real guest/renderer stall: this trace does not resolve that distinction.
- **Android composition check:** The 78 s trace has 2,536 actual SurfaceFlinger display-frame events, of which 134 were marked late (mainly SF stuffing) and just **one** marked SF GPU deadline missed. These are system-display events; Android FrameTimeline did **not** expose the guest's 3D-frame cadence via iDroid's SurfaceView/DisplayLink layer. The trace supplied **no GPU busy counters or GPU render-stage durations**. No evidence yet of persistent hardware GPU saturation, Android scheduler starvation, or a dominant buffer-release wait at the final display interface.
- **Source-relevant 0.12.0 fixes, not tested on this S20:** [#3892](https://github.com/tiann/iDroid/pull/3892) defers busy final IOSurface releases that previously caused up-to-three-second stalls in some Steam web views; [#3891](https://github.com/tiann/iDroid/pull/3891) moves small GPU memory-release waits off the client path; [#3773](https://github.com/tiann/iDroid/pull/3773) avoids repeated `/proc/self/maps` reads during QuartzCore memory sharing; [#3871](https://github.com/tiann/iDroid/pull/3871) improves guest performance hints but requires usable hint sessions. Pipeline-cache preservation [#3644](https://github.com/tiann/iDroid/pull/3644) principally targets **first-use** stalls, not persistent game-motion slowdown.
- **Source-level feasibility check:** The S20 host reported `surfaces: in place, cached`, matching the class of in-place GPU surfaces for which [#3891](https://github.com/tiann/iDroid/pull/3891) defers small block-release waits. That PR changes **`gpu/host/gpu-host.cpp` only**, so a properly rebuilt **matched v0.11 GPU host** is a narrower experimental candidate than a wholesale 0.12 merge, but no wait was correlated with this game's slow frames. [#3892](https://github.com/tiann/iDroid/pull/3892) changes the **GPU-host/ikernel protocol and IOSurface shared state together** and cannot safely be applied as a host-only library replacement. [#3773](https://github.com/tiann/iDroid/pull/3773) is a kernel `memobj`/`vm` change. A successful host-only compatibility test would not alone establish better 3D motion or app stability.
- **Next focused investigation:** Trace guest 3D/content update → Metal/IOSurface submission → GPU-host scheduling and final display, especially repeated or blocking IOSurface release. First determine whether a targeted, low-overhead diagnostic can separate **no new scene content** from **delayed GPU work** on an unchanged v0.3.3 build. Assess a **coherent** isolated iDroid 0.12 native+guest A/B update only if the distinction remains unresolved. Do not mix an unmatched 0.12 GPU host, Metal bundle, kernel or old 0.11 prebuilt. Preserve login, cache, signing and app-mode overlay; do not publish or claim a fix.

## v0.1.0: reproducible preallocation failure

Targeted guest syscall tracing captured four failures of Darwin `fcntl` command **`0x2a` / 42 (`F_PREALLOCATE`)**, each returning **`EINVAL` (errno 22)**:

```text
fcntl(0x35, 0x2a, ...) = errno 0x16
fcntl(0x36, 0x2a, ...) = errno 0x16
fcntl(0x39, 0x2a, ...) = errno 0x16
fcntl(0x2c, 0x2a, ...) = errno 0x16
```

Core ML/BNNS also reported **`BNNS Graph Compile: failed to preallocate file with error: Invalid argument`**. Examination of the v0.1.0 `kernel/bsd.cpp` implementation showed no guest `F_PREALLOCATE` handler.

- **Confirmed:** The syscall was unsupported and the failure reproducible.
- **Not established:** Whether that failure alone caused the white screen.

The upstream maintainer addressed `F_PREALLOCATE` (and StoreKit request handling) in **IpaEngine v0.2.0**, merged via [upstream PR #2](https://github.com/Ma7moud3ly/IpaEngine/pull/2), and said it should address [Frenzy issue #1](https://github.com/Ma7moud3ly/IpaEngine/issues/1). On the user's v0.2.0 test, the original preallocation errors were no longer present and the introductory UI became visible, but the app remained blocked at Continue.

## v0.2.0: remaining observations, not proven causes

Targeted `AppProduction` logs contained some combination of:

- **Core ML / Apple Neural Engine** errors, including unavailable `com.apple.appleneuralengine` services.
- **`IOSurfaceSharedEvent`** failures.
- Failed connections involving **`com.apple.usernotifications.listener`** and preferences/`cfprefsd`.
- Intermittent DNS/network failures for some Firebase-related endpoints.

There was evidence of successful network asset downloads as well. These messages are **diagnostic leads**, not a verified explanation for the stuck button.

The IpaEngine app-mode environment is deliberately smaller than full iDroid: [`docs/ipa-board.md`](ipa-board.md) documents the lack of an iOS Home Screen and notifications, and [`overlay/tools/fwprep/board.go`](../overlay/tools/fwprep/board.go) limits launched services. Its comments list `com.apple.usernotificationsd` among excluded services while `com.apple.cfprefsd.xpc.daemon` is retained. A `cfprefsd` connection error **does not by itself prove** the daemon was excluded. It is plausible that missing services or incompatible graphical/ML facilities matter to Frenzy, but no root cause has been isolated.

## v0.2.2: actual Galaxy S20 trace (December 27, 2026)

A user-supplied private ZIP collected at approximately 03:00 local device time shows **`0.2.2-test.6424ace` actually running** on Samsung SM-G981U1 / Android 13 with installed iOS firmware. This verifies on-device installation and diagnostic operation; it **does not prove** how the older `0.2.1` installation was replaced or whether its app data was retained. Do not commit the raw ZIP: it may contain sensitive URLs, identifiers and account material.

- Experimental profile: **all five services off** (`requested=`, `registered=`). This is not an all-on comparison.
- Bounded trace: 25,337,271 raw bytes from 02:57:57 to 03:00:13; `truncated=false`, `writeFailed=false`. The exported ZIP includes 28 timestamped host markers (**14 matching touch down/up pairs**) between **02:59:53.754 and 03:00:09.347**. These establish Android→guest **forwarding attempts only**, not actual digitizer delivery or a Frenzy tap handler call.
- `AppProduction` executed at approximately **02:59:08** and was alive during the recorded taps. It looked up audio and haptic services at approximately **02:59:54**, after the first recorded tap; causation is unverified. Guest timeline shows process **exit status 0** around **03:00:12**; Android records `StopRuntime → Kernel.restart` around **03:00:13**. No Frenzy crash was confirmed; these lifecycle events are compatible with a user-initiated runtime restart.
- Google Utilities reported **`NSURLErrorDomain -1200`** (TLS peer-trust failure while connecting to an analytics endpoint) around **02:59:37**. A UIKit **`Unbalanced calls to begin/end appearance transitions`** warning for `LaunchPlaceholderViewController` occurred at about the same time. **Both predate the first captured touch by ~16 seconds**; neither is a demonstrated cause of the Continue stall. Earlier v0.2.1 with services enabled had instead reported a **`-1004`** network error, not a controlled comparison.
- **Owner follow-up confirmed:** on this v0.2.2 test, Frenzy's Continue screen **visibly responds to the touch and haptic feedback occurs, but the screen does not advance**. This owner observation is stronger than host touch forwarding alone. However the archive contains no direct guest handler completion or in-scene navigation record.

**Next discriminating check:** Preserve this all-off baseline; capture the same `0.2.2` build with one controlled changed variable (all-on experimental services) **only if needed**, verifying fresh session timestamps. Prioritize a narrow guest digitizer/scene-boundary trace over speculative service, GPU, or TLS changes. Report last confirmed boundary rather than claiming a root cause.

## v0.2.3 — equal-priority network and presentation diagnostics (build verified)

The [v0.2.3 evidence audit](v0.2.3-evidence-audit.md) shows that existing network `-1200` and UIKit appearance warnings **predate** the first recorded Continue tap, and no app-attributed post-tap network failure or internal navigation result was observed. Accordingly, v0.2.3 makes **no speculative functional fix**.

[Signed APK run #52087286892](https://github.com/wenli767/IpaEngine/actions/runs/52087286892) passed native/Java build, bounded trace export and a focused two-lane classification/privacy test. It produced `0.2.3-test.4a7239e` (code `100012`) signed with the existing v0.2.2 permanent certificate. The new ZIP adds `experimental/post-tap-timeline.txt`, correlating host touch with guest network-error/service evidence and opt-in `ipa-board` scene/foreground markers. A missing scene event does **not** prove missing UIKit navigation; service lookups are **not** proof of successful network requests.

**Device testing remains outstanding.** The next authorized step is one install-over-v0.2.2 check that preserves iOS data, followed by one fresh Continue tap and private ZIP export. Do not recommend uninstalling, changing TLS security or broad VPN/firewall settings to force a result.

## v0.2.3: fresh December 27, 10:24–10:25 S20 session (private ZIP)

**On-device confirmation:** `0.2.3-test.4a7239e`, detailed logging targeting `AppProduction`, five optional services off, fresh capture started **10:24:09 CST**. ZIP collected at **10:25:19**, while capture was still active (session has no `finished` footer); the recording covers the first tap and the following 15 seconds. Keep the raw ZIP **private**.

- Five host down/up pairs: **10:24:27.191/.304**, **10:24:34.424/.554**, and **10:25:04.124/.303**, **.587/.753**, **10:25:05.085/.159**. Host forwarding is confirmed; user previously confirmed that Continue responds visually/haptically but does not navigate.
- The **new** `ipa-board` markers are present (`board_markers_seen=true`): scene creation, binder-add request, foreground-update request, client connection, and content state **2** all occurred **before** first tap. **No FrontBoard scene transition was logged after**; this does not tell us whether Frenzy tried an in-scene UIKit view-controller transition.
- The automatic `post-tap-timeline.txt` reported **zero printed network errors** and no post-tap presentation events. A **manual check of the underlying bounded guest log** found a service lookup the summary's narrow categories omit: `AppProduction` (PID **50**) looked up `com.apple.managedconfiguration.profiled.public` about **6.740 seconds after** the first tap, shortly after repeated `MCMeta.plist` metadata lookups returned ENOENT. **Not proof of a failed Mach service lookup, request result, missing daemon, or causal dependency.** `T look ... -1` uses -1 as a logged routine number, **not an availability result**.
- Source audit: `overlay/tools/fwprep/board.go` does not retain an explicitly named `profiled` job. `pruneAppMode` removes jobs absent from the app-mode allowlist. **The exact launchd job label/service mapping and whether this lookup is answered have not been established.**
- Crucial comparison: in the **v0.2.2** capture the *same* `AppProduction` managed-configuration service lookup was observed about **12.8 seconds before** its first tap; `MCMeta.plist` lookups also occurred. This reduces confidence that the newer post-tap occurrence was caused by Continue.
- `NSURLErrorDomain -1200` occurred about **16.8 seconds before** the first v0.2.2 tap, but **did not occur in this v0.2.3 capture**. The UIKit `LaunchPlaceholderViewController` unbalanced-appearance warning recurred at about **6.5 seconds before** the first tap. No `AppProduction` exit or confirmed crash appeared through the captured endpoint; there are no observed app-attributed post-tap HTTP request outcomes. Absence of an HTTP error in this log **does not prove networking works**.
- v0.2.3's timeline extractor therefore **omits a potentially relevant service category**, and its guest tracing cannot observe app-internal navigation or HTTP request completion. Do not equate an empty post-tap summary with no app activity.

**One next investigative task (read-only, before another APK):** Compare the actual app-mode pruned launchd service contracts and `ipa-board` initial scene/appearance behavior against pinned full iDroid/SpringBoard, focusing on the recurring pre-tap UIKit warning and `profiled`/configuration-profile availability. Identify a concrete observable failure or make a single falsifiable, reversible compatibility probe. Do **not** repeat the same broad capture or change TLS verification, VPN, or service profiles without new evidence.

## Obtaining detailed logs

Ordinary **Share Logs** was insufficient for troubleshooting some early app startup events. During the investigation:

1. Wireless **ADB** from **Termux** was used to place guest kernel logging arguments in IpaEngine's private `files/ikernel.args`.
2. Tracing was narrowed to the guest process `AppProduction` (notably `--log trap --only AppProduction`), and iOS was stopped/restarted for the arguments to take effect.
3. The issue was reproduced and logs exported using **Share Logs**.
4. Earlier unrestricted tracing generated approximately **484 MB**, while an exported bundle was approximately **16 MB** and omitted relevant earlier events. Those sizes are observations from this debugging session, **not** fixed IpaEngine limits.

A command recorded during the chat for configuring an expanded targeted trace was:

```sh
printf '%s\n' '--log' 'trap' '--only' 'AppProduction,YapExperience' '--guest-env' 'OS_ACTIVITY_DT_MODE=1' | adb shell run-as ma7moud3ly.ipaengine tee files/ikernel.args
```

**Caveat:** This is a historical command captured in the conversation, not a newly verified command for every release. The narrower `--log trap --only AppProduction` configuration is the trace most directly associated with the original `F_PREALLOCATE` finding. Confirm available flags, package name, and file handling against the installed build before reuse.

**Requested improvement:** An optional **Detailed Logging** toggle in IpaEngine Settings, with per-app filtering, bounded output, and useful **Share Logs** export, so diagnosing compatibility problems does not require ADB.

## Open questions / next checks

1. **Frenzy under IpaEngine:** Why does the v0.2.0 introduction register a tap but fail to transition? Correlate its event with targeted logs; compare services and behavior to full iDroid. Do not assume any listed Core ML, notification, preferences, or graphics warning is causal.
2. **Frenzy under iDroid:** Check Android Messages' **Spam & blocked** for the verification SMS, then retry within reasonable rate limits. Merely reaching the code-entry screen (or tapping Resend Code) does not establish that the verification request was accepted by Frenzy's server. iDroid need not receive SMS itself; the number's actual Android phone can receive the code.
3. **Evidence for upstream:** Add a concise v0.2.0 update and a redacted log bundle/screen recording to **existing [issue #1](https://github.com/Ma7moud3ly/IpaEngine/issues/1)**. A new issue is not needed for the same Frenzy failure. Detailed-logging UX may be suggested briefly in the comment.
4. **Source synchronization:** Upstream **v0.2.0** is merged into this fork. No unsuccessful experimental code changes were added in this merge; this note remains historical testing evidence.

## References

- [IpaEngine upstream issue #1 — Frenzy white screen and F_PREALLOCATE](https://github.com/Ma7moud3ly/IpaEngine/issues/1) (includes the maintainer's reply).
- [IpaEngine upstream PR #2 — v0.2.0](https://github.com/Ma7moud3ly/IpaEngine/pull/2).
- [IpaEngine v0.2.0 release](https://github.com/Ma7moud3ly/IpaEngine/releases/tag/v0.2.0).
- [iDroid upstream](https://github.com/tiann/iDroid).
- [IpaEngine app-mode/service design](ipa-board.md) and [repository structure](structure.md).

**Privacy:** Before publicly posting log archives or recordings, remove phone numbers, verification codes, account identifiers, credentials, tokens, and any other sensitive content.
