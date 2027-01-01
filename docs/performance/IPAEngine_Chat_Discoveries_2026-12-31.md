# IPAEngine — Consolidated Chat Discoveries and Development Record

> Archived source summary from the second account. This file preserves historical claims, including superseded or conflicting ones. Use the [maintained investigation routes](https://github.com/wenli767/IpaEngine/blob/main/docs/investigation/INDEX.md) for reconciled results. The import excludes private filenames and unrelated personal context. No actions or authorizations follow from this snapshot.

**As of:** 2026-12-31 (America/Chicago)  
**Scope:** IPAEngine / iDroid / the user's IPAEngine fork, primarily 2026-12-24 through 2026-12-31.  
**Evidence boundary:** **Chat-only.** Compiled from the conversation snippets available in this session and retrieved summaries of prior ChatGPT conversations. **Not** compiled by inspecting IPAEngine repositories, app binaries, raw attached log ZIPs, GitHub Actions, or the web.
**Purpose:** Preserve discoveries, decisions, experiments, negative results, source-analysis claims, actual device observations, and unresolved work without pretending that a compiled APK or a plausible explanation proves a working fix.

> **Important reliability note:** This is an evidence-indexed reconstruction, **not a complete export of every past chat message**. Some earlier chat summaries were truncated or describe different points in an evolving branch. Measurements below are *historical chat-reported measurements*, not independently recomputed numbers. Where two accounts appear to conflict, both are noted rather than silently reconciled.

## 1. How to read this record

| Label | Meaning |
|---|---|
| **USER OBSERVED** | User directly reported real behavior on a physical device or in the UI. |
| **LOG-REPORTED** | A prior chat reported a measurement or event from a supplied log; the underlying ZIP was **not reopened for this document**. |
| **CODE-REVIEW-REPORTED** | A prior chat described specific source-code findings; not rechecked against current repository content. |
| **BUILD-REPORTED** | A prior assistant said a build/sign/release succeeded; not independently verified now. |
| **PLAN / UNTESTED** | A suggestion, design, or build whose intended behavior has not been demonstrated. |
| **HYPOTHESIS** | Possible explanation requiring causal testing; must not be promoted to a diagnosis. |

**Three separate acceptance gates:** (1) source/build passes; (2) app launches, installs iOS, and starts games; (3) the intended **Frenzy / Tiny You** problem improves on the Galaxy S20 under comparable conditions. Passing an earlier gate does not imply passing a later one.

## 2. Executive findings: what has actually been learned

1. **Frenzy's old Continue blocker was a missing service, not the conspicuous graphics, notification, Core ML, or DNS errors.** Official IPAEngine **v0.3.0** added **`com.apple.mediaparserd`** to the allowed service set. Chat comparisons attributed the move past Frenzy's intro/Continue screen to that upstream change. Earlier investigation considered several other services but missed this dependency. **Strongest known causal compatibility discovery.**
2. **The JIT/PAuth optimization delivered a real user-noticed improvement.** In one uncontrolled comparison of S20 runs, delivered FPS was reported as **36.1 → 48.0**, with PAuth traps falling **~471,000 → ~7,600/s** from v0.3.12 to v0.3.13; the user reported smoother play. The uncontrolled nature prevents assigning all FPS gain to one cause. **Do not discard this valid fix because other JIT fallback misses remain.**
3. **Keyboard/number entry was separately fixed.** The standard Android keyboard and phone-number entry/login worked in later testing. A v0.3.17 test showed keyboard registration after the iOS files finished downloading, with an ADB `kbd` action; a proposed `v0.3.17.1` auto-registration change was discussed. Account/SMS verification and keypad wiring varied by branch/version.
4. **Gameplay slowdown remains unresolved.** Frenzy's delivered 3D frame rate can collapse from roughly **60 FPS** to single digits / low teens despite **zero Android buffer-wait/drop counts** in tested traces. The evidence points at frames *not being produced/submitted on time* somewhere upstream of the Android compositor; it does **not** prove that the GPU, CPU, IPC, frame compiler, or one shader is the sole cause.
5. **Audio failures are measurable and recurrent.** Multiple Tiny You/Frenzy sessions showed PCM underproduction, underruns/re-primes, and Android-inserted silence. Linux scheduling data showed the PCM writer running **`SCHED_OTHER`, nice -6**, despite iOS real-time policy requests; this is a credible scheduling lead but not final causal proof.
6. **The S20's system Vulkan driver is not a proven replacement for Turnip.** The Samsung Vulkan path was rejected by translator requirements (reported features included `shaderInt64`, timeline semaphores, descriptor indexing/capacity). Bundled **Turnip runs on Adreno 650**, but certain Metal→Vulkan/WebKit pipelines fail, including **`DualSourceBlending` / `MaxFragmentDualSrcAttachments`: required 3, available 1** and `path_blit_frag_lph`. Unsupported GPU paths do not simply imply that the CPU transparently renders the whole frame.
7. **Later graphics/backend experiments caused regressions.** v0.3.26–v0.3.29 attempts encountered black screens, MPS/IOSurface errors, and missing lazy-store startup, with incomplete recovery. Separate performance-branch variants caused repeated SIGSEGVs; a rollback to an older GPU host was not by itself enough to restore Frenzy.
8. **The iDroid v0.14 fork was not a clean port.** Chat-reported source analysis found 179 residual v0.13 overlay files and global `ipa-back.dylib` injection, with repeated early Frenzy SIGSEGVs even when JIT was disabled. v0.14.2 improved diagnostics, not demonstrated compatibility. **Highway Afterglow working there proves not every app fails.**
9. **Cloud Android installation/testing was partially built, not yet a proven unattended Frenzy loop.** Native ARM64 Android 13 Redroid and a cached GitHub testing flow could install/run IPAEngine and gather some outputs. Download-iOS and playable 3D automation were not reliably verified; an early `Download iOS` click remained visually unchanged for ~25 minutes. Do not claim autonomous game optimization is solved.
10. **Screen clipping is a distinct unresolved problem.** Frenzy menus / Tiny You's **Open Pack** were clipped, while Highway Afterglow displayed lower buttons. Fullscreen alone did not solve it; changing the emulated viewport to `1170x2532@3` introduced side bars without fixing the clipping.

## 3. Objective, device, and test baseline

### Primary goal

Run **Frenzy** and the game **Tiny You** smoothly on a **Samsung Galaxy S20** while maintaining compatibility, audio, keyboard/input, and practical installation. The user repeatedly asked for **causal source/log diagnosis**, not stacking speculative performance patches, and for a **repeatable automated test–analyze–fix loop** instead of reinstalling APKs and manually sharing logs for every iteration.

### Devices and environment mentioned

- **Primary physical device:** Galaxy S20, Snapdragon 865, **Adreno 650**, Android 13; a prior chat described **12 GB RAM**. The target model reported in this conversation is **SM-G981U1**. A separate chat compared a **SM-G780G-IN3** as a hardware-match candidate for testing; do not confuse it with the actual phone.
- **Comparison device:** Galaxy Tab **S8+**, where Frenzy also lagged using iDroid **0.12**. More raw power alone did not remove the issue.
- **Candidate spare device:** Galaxy **S9** via ADB when available; not established as a performance-equivalent test device.
- **Games/apps:** **Frenzy**, **Tiny You** (correct title; previously misnamed Tiny Town), **Highway Afterglow** (working comparison app/game), and **Aidoku** (worked in an early IPAEngine context).
- **Graphics stack under study:** iOS Metal → compatibility translation to Vulkan → bundled Mesa **Turnip** for Adreno → Android display path; WebKit/Core Animation and IOSurface complicate the path.
- **Version baselines must be distinguished:** official IPAEngine v0.3.0; fork versions v0.3.x; experimental `0.3.0-perf.*`; the separate **iDroid 0.14 Lab** family; planning branches `v0.4.0/0.4.1`. They are not one monotonic sequence of proven improvements.

## 4. Chronological compatibility discoveries

### 2026-12-24 through 2026-12-27: startup and login

- **IPAEngine v0.1 — USER OBSERVED:** Frenzy showed a white/blank screen. iOS and Vulkan/Turnip initialization appeared in logs, but no dispositive Frenzy crash trace was found.
- **IPAEngine v0.2.0 — LOG-REPORTED:** `F_PREALLOCATE`/BNNS preallocation behavior was repaired; four such calls were reported successful. Frenzy progressed to an introduction screen, then stopped at **Continue**. The app responded to a tap/haptic signal, so a crash could not simply be assumed.
- **Other concurrent errors were not proven causes:** `usernotificationsd`, `cfprefsd`, PluginKit/`pluginkit.pkd`, `nehelper`, `UserEventAgent-System`, `accountsd`, Core ML/Neural Engine, Firebase DNS, and `IOSurfaceSharedEvent` errors. Some Firebase requests/assets still worked, and Safari could reach `https://example.com`. An early log had eight IOSurfaceSharedEvent failures. Successful internet connectivity ruled out a blanket network-outage explanation, not every app-specific authentication failure.
- **Full iDroid comparison — USER OBSERVED:** Frenzy reached phone/SMS verification where IPAEngine had stopped. Account/text-code availability could still block actual registration. iDroid was a **compatibility reference**, not proof that any one guessed service caused the IPAEngine blocker.
- **Official IPAEngine v0.3.0 — strongest root cause in chat:** Added missing **`com.apple.mediaparserd`** service permission; subsequent Frenzy behavior advanced past Continue, consistent with media/video/sound dependency during entry. This came from an upstream comparison, **not** prior attempts to restore notification/network/PluginKit services.
- **Decision:** For future startup stalls, locate the exact blocked action, the consumer and producer/service, compare to working upstream/reference code, and test recovery. Do **not** select a fault from the loudest log message.

### iDroid versions and reference behavior

- iDroid **0.11** was repeatedly used as a stable older GPU/backend comparison. Prior discussions said it already contained Vulkan-side optimizations and `M2V_TRACE_PASSES=16`.
- iDroid **0.12** included upstream GPU/thread changes, but **Frenzy still lagged on the Galaxy Tab S8+**. Its Mesa source was described as pinned to commit `fe24cba...`, shared with 0.11; a version bump alone did not prove a new graphics-driver fix.
- iDroid **0.13** became a candidate reference for later GPU compatibility work, with a required matching guest-Metal/host-GPU bundle; copying only one side introduced additional risk.
- iDroid **0.14** introduced a separate compatibility challenge. The Lab build/port is analyzed below.

## 5. Version and experiment ledger

The entries below capture **what the chats reported at that moment**. A version being discussed, signed, or uploaded is not evidence that it passed S20 gameplay tests.

| Version / effort | Chat-reported state and notable result | Confidence / limit |
|---|---|---|
| `v0.1` | Frenzy blank/white screen. | USER OBSERVED; cause unresolved. |
| `v0.2.0` | `F_PREALLOCATE` fixed; intro visible, Continue still blocked. | USER OBSERVED + LOG-REPORTED. |
| **official `v0.3.0`** | `com.apple.mediaparserd` allowed; Frenzy Continue blocker addressed. | Strong upstream comparison described in chat. |
| `v0.3.3` | Frenzy visibly stuttered even when some FPS overlays showed ~60; Perfetto indicated guest CPU activity and relatively few GPU submissions. | Observed issue; causal root not proven. |
| `v0.3.12` | JIT patching recognized a mapping but sometimes did not activate. Maximum-protection / WebKit separated JIT-heap semantics investigated. | Historical code-analysis claim. |
| **`v0.3.13`** | JIT/PAuth improvement enabled; FPS 36.1→48.0 and trap rate ~471k→7.6k/s across compared runs. | USER OBSERVED improvement; uncontrolled benchmark. |
| `v0.3.14` | Experimental JS-number conversion, reduced logging allocation, frame/audio attribution; JIT PAuth ON, fast conversion ON, logging ON, GPU deferred release OFF. Tiny You loaded in 39.87 s. | BUILD/LOG-REPORTED; overall speed gain unproven. |
| `v0.3.15` | Proposed targets: 80% fewer audio interruptions, load <20 s, 50% fewer severe stalls, worst <200 ms. | PLAN only in retrieved account. |
| `v0.3.17` | Important working comparison baseline; keyboard worked after completed iOS download and ADB `kbd` registration. | USER OBSERVED; not proof all performance problems solved. |
| `v0.3.17.1` | Deferred automatic keyboard registration discussed on `work/v0.3.17-kbd-auto`. | Proposal/work branch; no verified deployed result here. |
| `v0.3.18` | Initially considered many independent experiment toggles; later user rejected toggle complexity and requested clean diagnostic focus. Installed build had package versionCode **103232**. | Mixed history; do not conflate plans with delivered scope. |
| `v0.3.19` | Single opt-in recording / manual `Opening` / `Playable` markers and one ZIP log-sharing flow. Recording said to begin at iOS boot when enabled. | Chat-described implementation; scope changed further. |
| **`v0.3.20`** | Agreed clean official v0.3.0 base plus established JIT/PAuth, three focused diagnostic tracks, one recorder, manual markers, Share Logs ZIP; no speculative optimizations or toggle farm. Upgrade target versionCode **103242**, over 103232, with same package/signature. | Earlier audit said source checks passed but device behavior unverified; later chats mention runtime logs. Treat as evolving, not all tested at plan time. |
| `v0.3.21` | WebKit GPU pipeline aborts; PCM scheduler and diagnostics analyzed. | LOG-REPORTED. |
| `v0.3.22` | Additional WebKit illegal-instruction/zero-PC load failures and audio re-primes; installed on hosted native ARM64 Android but game not proven. | LOG-REPORTED + cloud-install evidence. |
| `v0.3.23` | Signed diagnostic build reportedly published (`versionCode 103272`); Tiny You playability marker ~40.216 s and marked audio failures. | BUILD/LOG-REPORTED. |
| `v0.3.24` | An omitted `LazyStore.start()` was identified in a later analysis; potentially affected firmware/resource fetching and launch. | CODE-REVIEW-REPORTED, causal role not established for every crash. |
| **`v0.3.25`** | Built Samsung/system-Vulkan adapter priority and Mesa **27.0-devel Turnip**; system Vulkan rejected, Turnip initialized; WebKit GPU failed dual-source blending; substantial audio underruns. | BUILD + LOG-REPORTED; no performance cure. |
| `v0.3.26` | Pulled iDroid v0.13 GPU host/XR blend workaround; after loading, user saw a **black screen**. | USER OBSERVED regression. |
| `v0.3.27` | Reported GPU-host rollback toward iDroid v0.11 while retaining Turnip 27; direct **Save Logs to Downloads** added; earlier MPS/IOSurface issues not conclusively fixed. | BUILD/CODE-REVIEW-REPORTED; do not assume healthy gameplay. |
| `v0.3.28` | Restored `LazyStore.start()`; later logs showed `store.sock` resource fetching and a 2 GiB pool; no current MPS crash in one account, but IOSurface layout rejections persisted. | LOG-REPORTED partial recovery. |
| `v0.3.29` | Matched iDroid v0.13 guest Metal to host GPU side; user still reported the **same black-screen problem**. | USER OBSERVED failure; IOSurface cause unresolved. |
| `0.3.0-perf.1` | Broad performance experimental build spanning JIT/PAuth, JSCVT, Mach IPC, GPU/display, audio, recording (~47 files reported). | BUILD-REPORTED; many simultaneous variables. |
| `0.3.0-perf.2` | Added GPU retirement/IOSurface, PCM, memory/file prefetch experiments (~20 files reported); severe stalls and one hard phone reboot occurred during testing. | USER OBSERVED hazard; causation not proven. |
| `0.3.0-perf.3` | Added IOSurface retirement toggle (OFF default) but OFF did **not** remove prior async GPU-release worker/rewritten IOSurface path. Repeat early SIGSEGVs. | Important failed-control lesson. |
| `0.3.0-perf.4` | Returned host/IOSurface code to a matched iDroid v0.11 reference; signed APK reported built, yet Frenzy still crashed **6/6** launches with PC=0. | USER OBSERVED; rollback insufficient. |
| `0.3.0-perf.5` | Direct-to-Downloads log-saving described as source-only at one checkpoint. | Not verified installed in this branch. |
| `v0.4.0` | Earlier iDroid v0.13 migration experiment, reportedly built; GPU corruption/behavior still needed S20 comparison against v0.3.17. | Separate workstream; not a proven successor. |
| `v0.4.1` | Plan to restore compatibility and investigate graphics, FJCVTZS/Mach IPC, PCM audio, and loading. | PLAN only in retrieved account. |
| `iDroid v0.14 Lab` | Separate package **`dev.wenli767.ipaengine.idroid14`**, label **IPAEngine 0.14 Lab**, `v0.14.0-test.10be2a9`, versionCode **140137**. JIT, standard keyboard, logging ported. | BUILD-REPORTED, installer coexistence intended. |
| `v0.14.1` | Frenzy repeatedly crashed at launch, even with JIT off; log ~26,403 events/105 s; 11 launch SIGSEGVs and no useful backtrace. | USER/LOG-REPORTED failure. |
| `v0.14.2` | Build `v0.14.2-test.b37e6b7`; Frenzy failed **6/6** starts (SIGSEGV ~245–1,073 ms; state 1, never 2); ~9,472 records with zero ring loss, but crash PC context unavailable. Highway Afterglow worked. | Strong negative game-specific test. |

**Interpretation warning:** Version names above span several parallel branches. The table records chat statements, not a reconstructed Git commit graph. An older baseline may be safer than a newer experimental number.

## 6. JIT, PAuth, JavaScript, and Mach code paths

### Established improvement

- A JIT/PAuth patch was the one performance optimization repeatedly identified as **worth retaining**. In a historically reported Galaxy S20 comparison, PAuth traps dropped by roughly **98%** (471,000 to 7,600 per second), and delivered frame rate improved from **36.1 to 48.0 FPS**.
- A v0.3.12 diagnostic discussion suggested patches were detected but not actually enabled for some WebKit mappings. The technical thread discussed WebKit JIT heap maximum-protection requests; IPAEngine's handling of **maximum protection vs current protection**, `mprotect` failure bookkeeping, and a fail-closed policy. These are **code-analysis claims**, not independently verified here.
- Later source review identified **millions of failed fallback JIT lookups outside recognized JIT regions**. These may be optimization opportunities, but they **do not invalidate** the already-active successful PAuth patch.

### Other JavaScript/IPC possibilities

- Experimental **FJCVTZS/JSCVT** (number conversion) and **Mach IPC** optimizations were proposed or tried during different versions. Their independent benefits were not established by controlled S20 runs.
- Avoid attributing Frenzy frame stalls directly to one instruction, lock, or IPC path without correlation between **a specific stall**, the producing thread/process, blocked operation, and frame timeline.
- Do not rebuild the invasive iOS arm64e plug-in just to add earliest audio callbacks until a verified iOS plug-in build process and necessity have been established. Prior chat analysis said an Android-only build cannot necessarily instrument code inside a prebuilt iOS audio plug-in.

## 7. Rendering, Vulkan/Turnip, WebKit, IOSurface, and frame pacing

### Measured behavior, not yet a single diagnosis

- Frenzy 3D camera/movement could lower delivered FPS from ~60 to **~7–15 FPS**, occasionally **~1.9 FPS** in host GPU-frame observations. A series of reported intervals included **5.3, 14.5, 15.0, 7.2, 1.9 FPS**. Other traces reached ~14–19 FPS despite GPU command spans around **14–15 ms**.
- Multiple captures reported **zero dropped Android frames / zero Android buffer waits** while game FPS was low. This means the bottleneck is not simply Android refusing completed frames; the upstream frame source, WebKit/guest CPU, translation/submission, synchronization and driver remain open possibilities.
- Prior chats mentioned low GPU clocks around **305 MHz**, pipeline creation latency up to **~276 ms**, CPU/guest activity, and relatively few GPU submissions. These are **clues**, not proof that the GPU was underutilized because of any one specific cause.
- GPU host / render-pass optimization ideas included fewer render-pass restarts/barriers, improved cache/reuse, careful IOSurface lifetimes, deferred destruction, and precise frame-stage correlation. None alone earned a causal victory in the available evidence.

### Driver selection is more constrained than expected

- Samsung's **system Vulkan 1.1.128** adapter was reported rejected by the translation requirements (`shaderInt64`, timeline semaphores, descriptor indexing, descriptor capacity among issues). This does **not** mean the whole GPU is unusable; it means that backend did not meet the translation layer's advertised requirements.
- Bundled Turnip initialized **Adreno 650** and did execute GPU work. Mesa 27.0-devel was tried in a v0.3.25 line. A newer Turnip did not automatically make all Metal/WebKit graphics pipelines legal.
- Error: **`DualSourceBlending` / `MaxFragmentDualSrcAttachments`: `required: 3`, `available: 1`**. Another rejected WebKit pipeline appeared as **`path_blit_frag_lph`**. Some sessions logged WebKit GPU-process aborts on these incompatibilities. A separate `Error creating mps kernel: q=0` / SIGTRAP appeared after a later backend change.
- **Do not describe this as “the CPU must do all the shader rendering.”** CPUs can perform translation/compilation and fallback calculations, but an unsupported Vulkan pipeline can be rejected or crash, rather than silently rendered successfully on the CPU.

### Evidence from v0.3.21–v0.3.29

- **v0.3.21 LOG-REPORTED:** 66,449 events / five dropped; 5,208 swaps and 1,686 GPU phases turned out to describe the **system compositor/UI**, not Tiny You's frame timing. Three WebKit GPU-process aborts involved `path_blit_frag_lph`. **Lesson:** never mislabel host system-frame observations as app/game frames.
- **v0.3.22 LOG-REPORTED:** 1,473 WebKit GPU summaries, nine slow `WaitCompletions` (maximum ~107 ms), no slow synchronous submissions. WebKit Networking/WebContent terminated with illegal instruction in loading; zero instruction **`0x00000000`**, with one repeated fault address cited as **`0x19d7488a4`**. Repeated address does not alone identify the upstream bug.
- **v0.3.25 LOG-REPORTED:** system Vulkan failed the compatibility requirements, Turnip initialized, and a WebKit GPU pipeline later failed `DualSourceBlending`; three GPU crashes were counted in one account.
- **v0.3.26 USER OBSERVED:** iDroid v0.13 GPU host/XR blending change resulted in Frenzy showing black after loading. Logs reported attempted **1,024 MiB** allocation refusal, IOSurface layout refusal, and MPS kernel/SIGTRAP. These could be related but were not causally distinguished.
- **v0.3.27–.29:** rollback, memory accounting repair, restoration of `LazyStore.start()`, and then matching guest Metal bundle were tried. `store.sock` fetching returned, but **IOSurface create refused / no layout** and **black-screen behavior** remained. A suspicious request showed **864 KiB allocation** yet **1,408 KiB offset**; treating this invalid request as safe by bypassing checks was specifically unjustified. Hypothesis: unsupported shared-copy surface blocks yield stale/blank textures. **Not proven.**
- **perf.3/perf.4:** a supposed OFF toggle did not revert all underlying GPU/IOSurface changes; perf.4's matched rollback still crashed. **Isolation of variables matters; a toggle must truly restore the old code path.**

### Display sizing and clipping (separate problem)

- A later UI investigation described the IPAEngine fullscreen display as **1080×2400**, while the app content bounds remained **1080×2169** with roughly **78/153 px** reserved regions. The *Android fullscreen flag* alone did not solve clipped game controls.
- Frenzy navigation and Tiny You **Open Pack** were visibly clipped; **Highway Afterglow's lower buttons were shown correctly**. A test viewport of **`1170x2532@3`** made the output taller/narrower with black side bars yet still left clipping.
- The investigation pointed toward **iOS board/viewport or safe-area handling** (one chat named `ipa-board.c`) and possibly Frenzy-specific layout assumptions. **No finished fix verified.** Avoid assuming every title has the same safe-area behavior.

## 8. Audio: what the evidence actually says

### Symptoms and numbers

- The audio path involves iOS software/plug-in audio production, host relay/PCM writer, Android output, and kernel/device deadlines. A diagnostic must distinguish **producer underflow, host queueing, writer scheduling, device underrun, and inserted silence**.
- **v0.3.14 Tiny You LOG-REPORTED:** nominal **48,000 Hz** target; **46,353 incoming frames/s** in the measured interval; **277 Android underruns**, **148 re-primes**, and approximately **3.7 s** Android-inserted silence, with **zero host overflows**. The audio buffering policy had not been changed in that build.
- A separate earlier performance discussion described production around **28.3k frames/s vs 48k expected**. This was a different capture/interval, **not** the universal or average output rate of every run.
- **v0.3.23 LOG-REPORTED:** **352 re-primes**, **636 underruns**, and PCM writer **`SCHED_OTHER`, nice -6** while Tiny You became playable after **40.22 s**.
- **v0.3.25 LOG-REPORTED:** **411 underruns**, **226 re-primes**, **5.725 s** of Android-inserted silence, and a **299.6 ms blocking write**. Audio configured as **48 kHz stereo 32-bit** in a related run.
- **v0.3.21 LOG-REPORTED:** 11 iOS scheduling-policy requests acknowledged, but the PCM writer stayed **`SCHED_OTHER`, nice -6**; one analysis counted about **5.25 s runnable wait over 32.46 s**. Audio re-prime counts varied substantially by capture interval.
- **Earlier v0.3.23 discussion:** byte accounting across a relay interval was described as balanced even as the PCM writer accumulated **12.63 s runnable wait**. “Balanced bytes” did not eliminate possible scheduling/delivery timing problems.
- **v0.3.22:** approximately **598 playback re-primes** appeared in one log-based account; the excerpt of counter detail was incomplete, so no extra numbers are invented here.

### Scheduling findings and local ADB experiment

- iOS requested time-sensitive audio behavior, but the translation to Android/Linux was reported as **nice -6 with `SCHED_OTHER`**, not equivalent to sustained real-time scheduling. **CPU contention is credible**, yet it is not proven that scheduler policy alone fixes all audio gaps.
- The S20 process listing included **`uaudio_svc`**, **`sdm_dp_audio_no`**, `audioserver`, Android hardware audio-service identities (UID/GID examples such as 1000/1038), and an IPAEngine process. A thread listing attributed **11 `launchd`** and **6 `libikernel.so`** threads without an identifiable distinct PCM writer thread.
- A direct unprivileged **ADB `run-as ... taskset -ap ...`** experiment returned **permission denied**. Rootless `taskset` could not be used as a reliable fix to the IPAEngine audio thread's affinity/scheduler. Changes would require permitted app-level code/OS mechanisms or privileged access.
- A reversible **Auto → 30 Hz** display-frame-rate test (restart iOS, compare audio/stutter, restore Auto) was proposed near the end of this chat sequence. **No result is visible** in the retrieved record.

### Conclusion

**Confirmed problem:** playback underruns and inserted silence. **Not yet confirmed root:** whether the dominant shortage begins in guest PCM production, scheduling/runnable contention, blocking writes, host-buffer behavior, or a combination. Avoid reporting a timer/priority tweak as a verified cure without a before/after trace of the same audio route.

## 9. Loading, disk reads, WebKit crashes, and memory lifecycle

- Repeated Tiny You launch-to-playable times around **35–46 s** were documented. Specific sessions: **39.87 s** (v0.3.14) and **40.216–40.22 s** (v0.3.23). The v0.3.14 session also showed four severe stalls in the first 20 s, worst **~322 ms**, and initial FPS **37.35**.
- Earlier experiments with preload/readahead, data conversions, file caching, and telemetry allocation yielded no reliable established loading fix. Heavy compilation/disabled Core Animation precompiled pipelines were *plausible* but not proven on the measured critical path.
- **perf.2 LOG-REPORTED:** approximately **5,000 file fetches / 153 MiB** across one run, with **3,602 on-demand reads / 65.9 MiB** and **1,392 prefetches / 87.7 MiB**. Two anomalous stalls were approximately **18.93 s (17 frames)** and **18.56 s (1 frame)**. Seven iOS helper SIGKILL events in the archive were associated with prior boot state, so should not be mislabeled as simultaneous current-game crashes.
- **v0.3.22 LOG-REPORTED:** repeated zero-instruction illegal faults during WebKit launch; later analysis of v0.14 pointed to possible lazy-loader/`PROT_NONE` conflicts with speculative dyld-cache prefetch. Those are **investigative leads**, not a shared proven root cause.
- **Lazy-store regression:** a later source discussion found that **`LazyStore.start()` had been omitted** in one experimental line. v0.3.28 restoration was followed by `store.sock` resource fetches. This supports one real integration defect, but does **not** mean every remaining blank frame or SIGSEGV is caused by lazy-store startup.
- **perf.2 hard reboot — USER OBSERVED:** the user reported their **first phone-wide hard crash/restart** during an IPAEngine test; a ZIP log stopped abruptly at about **03:12:32** in the discussed capture. The user supplied a system bugreport. No causal proof identified thermal, GPU destruction, memory accounting, or kernel failure uniquely. Treat this branch as high risk for a primary phone.

## 10. Separate iDroid 0.14 Lab: why it failed

**Goal:** keep 0.14 as an independent app line rather than overwrite the established 0.3 installation. The Lab package was **`dev.wenli767.ipaengine.idroid14`**. Port only demonstrated improvements: JIT/PAuth, standard keyboard, and practical diagnostics. The binary was reportedly built and signed.

**What S20 testing revealed:**

- Frenzy repeatedly **SIGSEGV** on launch, even with **JIT disabled**. This rules out the simple claim that the new JIT optimization by itself caused every crash.
- A chat-reported source audit found **179 leftover v0.13 overlay files** in the supposedly 0.14-based build and `ipa-back.dylib` forced into every app. It also identified gaps in lazy memory, daemon restrictions, NumberPad hookup, updater behavior, GPU-host lineage, and launch testing.
- v0.14.1: **11** Frenzy launch SIGSEGVs in about **105 s** of logs, with no useful backtraces. v0.14.2: **6/6** Frenzy starts failed within roughly **245–1,073 ms**, failing before fully running; crash journal recorded unavailable fault context. Vulkan-system probing could fail then Turnip could recover; firmware prefetch counters showed zero failed batches in a separate account; none demonstrated a Frenzy repair.
- **Highway Afterglow worked** under v0.14, so an all-app / entire GPU-driver failure description would be overbroad.
- A later source lead was a prefetch worker touching **lazy-loaded dyld-cache `PROT_NONE` pages**. This was a **hypothesis**, not a postmortem-confirmed crash PC.

**Lesson:** start with a truly clean upstream base and transplant a *small, explicit* patch set with package/updater/lazy-memory/service/GPU compatibility checks. More test instrumentation does not substitute for fixing the early launch crash. No available chat demonstrates successful v0.14 Frenzy gameplay.

## 11. Experiment-branch regression and recovery lessons

- `0.3.0-perf.1` bundled a wide performance scope. The user's later objection was that combining many plausible fixes before establishing the baseline made regressions and causal comparisons difficult.
- `perf.2` altered GPU retirement/IOSurface and PCM/memory/file prefetch. Testing produced severe stalls and a system-wide reboot report. A crash-free APK build or an apparently reversible UI option did not prove safety.
- `perf.3`'s IOSurface retirement switch, when **OFF**, still left new async GPU-release work and a rewritten retirement implementation live. Thus “OFF” was not a true baseline. In a reported test there were **12 early SIGSEGVs**, some within ~2–5 s, with PC/fault-address zero.
- `perf.4` restored matched iDroid v0.11 host and IOSurface code and still failed **6/6** Frenzy launches. One report gave **PC=0, LR=0x240a4b674** and an identical-looking call stack. A null branch target was clear, but precisely which changed component produced it was **not**. Rolling back one subsystem did not eliminate other modifications (JIT/JSCVT/IPC/audio/prefetch, etc.).
- `perf.5` Downloads-saving was described as source-only in that line; do not mix this with the previously reported v0.3.27 direct Downloads feature.

**General experimental rule:** change one causally motivated subsystem at a time when measuring a regression; verify an OFF toggle actually executes the old path, and compare **the same game, build lineage, camera movement, loading phase, and device conditions**.

## 12. Diagnostics and what an adequate log must establish

The user's **three recurring targets** became:

1. **Tiny You loading:** the blocking service/resource/operation between opening and playable (not just total elapsed time).
2. **Frenzy gameplay stutter:** host/guest frame production, swap submission, GPU completion, Android display, and the gap between them; distinguish UI compositor frames from game frames.
3. **Audio glitches:** iOS PCM production, relay, writer wake/runnable time, Android output/underruns, inserted silence, and specific times overlapping graphics/CPU stalls.

**Preferred diagnostic behavior reached in the chats:** retain the **successful JIT/PAuth fix**; one bounded, opt-in recording flow; **Opening** / **Playable** manual markers when necessary; existing **Share Logs** single ZIP, without redundant recording screens, toggle sprawl, or a separate invasive iOS audio-driver rebuild. A later branch added **Save Logs to Downloads** as a user-requested practical improvement, but integration varied by branch.

**Quality checks learned from logs:**

- Do not count **system compositor swaps** as Tiny You gameplay frames.
- Distinguish **current boot** errors from helper crashes in an old-boot archive.
- Do not equate presence of `GPU process abort`, `Core ML error`, or `DNS failure` with the user-observed blocker absent causal tracing.
- Preserve timestamps and correlate the same interval across app state, guest work, file I/O, audio output, GPU and scheduler.
- Diagnostics must actually **report incident-level conclusions**, not merely produce larger ZIP files or uncorrelated trace streams.
- Rebuilding repeatedly when a source-code regression is visible is not a substitute for auditing the changed files against the last working reference.

## 13. Cloud / autonomous Android testing: attempted paths

### Desired result

A **$0**-cost autonomous loop, remotely accessible through GitHub, that can **build an APK → install/update on Android → configure/load iOS → navigate Frenzy → start Tiny You → gather logs/screenshots → analyze a failing interval → implement a targeted fix → retest**. The user wanted to avoid repeated manual APK downloads, installs, game sessions, and log transfers. Preserve privacy and avoid unrestricted access to a personal phone.

### What was actually reached in chat history

- GitHub Actions had Android emulation/build jobs; a standard x86/x86-64 emulator could show the **IPAEngine setup UI** via ARM translation but **not** prove ARM-native game graphics or performance.
- A **native ARM64 Android 13 Redroid** environment installed a **v0.3.22** APK. Early automation failed to open a **non-exported** internal activity; launch through the normal app entry point fixed that testing error. One later run reached IPAEngine UI, but pressing **Download iOS** produced no visible state change after about **25 minutes**: **no verified iOS install, Frenzy navigation, or Tiny You gameplay** in that capture.
- In-app iOS installer was later clarified as `fwprep net-install`, about **1.5 GiB download** and **~3 GiB space**. A previously suggested **50 GiB requirement** was not supported for this installer flow.
- Another chat said GitHub-hosted Redroid testing with **cached Android/iOS state**, APK updates, launch/input/screenshots and diagnostics had been implemented and CI succeeded by Dec 30. **Even there, playable 3D-game visual verification had not been established.** This is partial infrastructure success, not an end-to-end self-healing loop.
- An alternative discussed was attaching a **spare Galaxy S9** via ADB, or temporarily using **wireless ADB / Tailscale** with explicit authorization and read-only checks first. A direct unattended privileged connection to the user's only private S20 was neither established nor assumed safe.
- Running the test with a free cloud device cannot replicate **all** S20 thermal/GPU/driver behavior, even if it is ARM64. Device-specific compatibility must eventually be tested on actual or meaningfully comparable Adreno hardware.

### Present limitation of the automation idea

The build/deploy/log infrastructure progressed further than **reliable application/game control**, and it did **not** reach an independently verified unattended “improve until fixed” process. The proposed remote-agent/CI loop should be described as **partially implemented**, with the iOS setup and gameplay automation still acceptance blockers.

## 14. Repeated user decisions and constraints

These are historically stated **project requirements**, not assumptions about what a newer plan may authorize:

- **Prioritize actual game behavior** over speculative code optimization or build success.
- Before a fix, compare **official upstream and known-working references**. The `mediaparserd` miss is the central example of why.
- **Do not drift from the agreed build plan.** Multiple v0.3.18–v0.3.20 reviews found unapproved toggles/extra GPU work, misimplemented diagnostic scopes, and version/package risks.
- Avoid accumulating a **toggle farm**. The v0.3.20 agreement was **JIT fix + only the three diagnostics + necessary logging** on a clean v0.3.0 foundation, without extra unrelated “performance fixes.”
- An upgraded APK must preserve **package ID/signature/data**, and have increasing **versionCode**; v0.3.18 (103232) → planned v0.3.20 (103242) was a specific compatibility condition. The 0.14 Lab was instead deliberately separate.
- Make logs practical: ideally a direct **Downloads** ZIP rather than a share flow that gets stuck. Do not confuse a proposed/downloads change in one branch with verified behavior in all others.
- When an APK, runtime, or improvement is claimed, distinguish **source checks**, **signing/install**, **Frenzy start**, and **actual smooth gameplay**.
- Keep experiments reversible and safety-conscious after the first observed **whole-phone hard reboot**.
- Prefer a hosted automated test loop, **not** perpetual manual S20 experimentation or depending on access to a private computer. A user stated a **$0** budget for hosted testing.
- When a problem is visible in changed source, inventory changes and analyze the **actual failing path** rather than reflexively shipping another guess.

## 15. Open issues at the last available chat checkpoint

| Priority | Issue | Proven so far | Still needs to be established |
|---|---|---|---|
| **P0** | Frenzy compatibility after risky graphics/0.14 ports | v0.3.26–.29 black-screen regression; 0.14.2 and perf.4 early SIGSEGVs | Smallest bad change and exact crash/render-producer dependency using a known-good baseline. |
| **P0** | Device safety | One whole-phone reboot after perf.2-era experiment | Which exact changed subsystem, if any, contributed; avoid repeating broadly coupled tests on primary device. |
| **P1** | Frenzy 3D stutter | FPS collapse with no Android buffer-drop explanation | Per-frame guest→host submission timeline, CPU runnable/blocking evidence, shader/driver stall attribution. |
| **P1** | Audio stutter/silence | Underproduction, re-primes, device underruns, inserted silence, PCM writer `SCHED_OTHER` | Producer vs writer vs output-side deadline, in matched audio failure windows. |
| **P1** | Tiny You loading | ~40-second launch-to-playable; WebKit/IO events | Actual critical-path operation(s), waiting dependency and producer; whether prefetch/compiler is causal. |
| **P1** | 0.14 clean-base correctness | Early repeated SIGSEGV; mixed 0.13 overlay/source reported | Source-clean port, lazy protection/prefetch alignment, services, matching GPU stack; successful S20 Frenzy launch. |
| **P2** | Frenzy menu/Open Pack clipping | Fullscreen and alternate viewport did not fix; Highway Afterglow differs | iOS viewport/safe-area contract and game-specific size expectations. |
| **P2** | Fully automatic testing | ARM64 Android host and CI partial success | Reliable iOS download/state restore, game navigation, playable screenshots, hardware representativeness and loop completion. |
| **P2** | Downloads log export consistency | Implemented/reported in at least one line | Which released APKs actually put ZIP in Android Downloads without hanging. |
| **P3** | Failed JIT lookups outside allowed regions | Repeated fallback lookups in source analysis | Quantified cost and safe bypass with controlled FPS test, without regressing PAuth. |

### Suggested evidence-driven continuation (not an authorization to modify code)

1. Pick one **verified, stable, installable baseline** rather than mixing the newest branch names; preserve the proven `mediaparserd`, JIT/PAuth, keyboard, and diagnostic wins.
2. Inventory the exact changed files/features between the baseline and the specific failing version. For startup/black-screen bugs, trace the **first fatal operation**, not the loudest secondary error.
3. For each of the three long-standing performance symptoms, collect one synchronized, bounded incident trace and determine the **producer→consumer dependency** before altering the implementation.
4. Keep **graphics**, **audio**, **loading**, **clipping**, and **testing infrastructure** as distinct issues until shared causation is demonstrated.
5. Use automated test results only for the acceptance gate they demonstrably cover. A cloud APK install is not an S20 gameplay benchmark.

## 16. Referenced chat sessions and attachments (inventory only)

This section helps locate original evidence in the user's chat archive. **The attachments were not opened or analyzed while creating this document**, so a filename's presence is only proof that it was mentioned in visible chat history.

### Chat session topics visible in the available recent-chat context

- **2026-12-24–27:** IPAEngine fork startup, iDroid compatibility comparison, `F_PREALLOCATE`, Continue service-dependency investigation, official v0.3.0 `mediaparserd` discovery, iDroid 0.11 vs 0.12 stutter.
- **2026-12-28–29:** Frenzy FPS/Perfetto logs, JIT/PAuth protection semantics, Tiny You/audio/load analysis, v0.3.14–.20 plans and fidelity audits, keyboard fix publication, source-code and GPU analysis, v0.4.x plan.
- **2026-12-29–30:** v0.14 launch and crash investigations, v0.14.1/.2, v0.3.20–.25 logs, WebKit GPU failures, Vulkan/Turnip system adapter, remote ARM64/Redroid experiments.
- **2026-12-30:** perf.1–.4 broad performance experiments, S20 hard reboot and bugreport, v0.3.26–.29 black-screen regressions, IOSurface/lazy-store/GPU-host analysis, log-to-Downloads changes, request for an autonomous test loop.
- **2026-12-31 (in the retrieved history):** screen/safe-area clipping, ADB registration and permission limitations, audio-service process/thread mapping, proposed reversible display-frame-rate experiment.

### Private attachment inventory omitted

The supplied record listed 14 log ZIPs, one device bugreport and a separate analysis filename. The filenames are omitted from this public snapshot. None of those attachments was opened for this import.

### Identifiers and evidence breadcrumbs from chats

```text
Primary fork/subject: IPAEngine / iDroid
Frenzy entry blocker: com.apple.mediaparserd
Android package for separate 0.14 Lab: dev.wenli767.ipaengine.idroid14
Reported 0.14 Lab build: v0.14.0-test.10be2a9, versionCode 140137
Reported 0.14.2: v0.14.2-test.b37e6b7
Reported 0.3.18 versionCode: 103232
Target 0.3.20 upgrade versionCode: 103242
Reported 0.3.23 versionCode: 103272
Performance branch label: work/v0.3-performance-lab
Keyboard auto-registration work branch: work/v0.3.17-kbd-auto
Official baseline discussed: IPAEngine v0.3.0
Older iDroid GPU-host reference: v0.11
Later candidate matched Metal/GPU host: iDroid v0.13
System-Vulkan feature incompatibility; fallback: bundled Turnip
Dual-source failure: MaxFragmentDualSrcAttachments required 3 / available 1
Related WebKit GPU pipeline: path_blit_frag_lph
Audio writer policy: SCHED_OTHER, nice -6
```

## 17. Preservation / verification checklist for whoever uses this later

- This document **does not claim** that a new fix, APK, or GitHub commit was made.
- Before acting on a version statement, confirm the actual **branch/commit**, APK identity, versionCode, signer, and test environment; these may differ across historical chats.
- Before reusing a diagnostic measurement, reopen the original ZIP and confirm whether it belongs to **the same test session/boot/game**.
- Always separate **USER OBSERVED** from previous assistant interpretations. Prior assistant source-audit and build claims are useful investigative leads, **not an independent current audit**.
- Do not regard an untested theory as established merely because it appears in a plan or repeated answer.
- Keep the **official v0.3.0 media-parser service**, **working JIT/PAuth**, **working keyboard path**, and **reproducible log collection** in view as preservation requirements, but validate each in the chosen base rather than copying code blindly.

---

**End of chat-only record.** Prepared as an offline Markdown artifact from available ChatGPT conversation history on 2026-12-31; omissions may reflect inaccessible/full-text chat details rather than a finding that an event never happened.
