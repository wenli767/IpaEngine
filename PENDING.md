# IPAEngine performance handoff

## v0.3.12 JIT allocation lifecycle correction

Active work: `work/v0.3.12-jit-lifecycle`, based on v0.3.11. Both v0.3.11 captures with owner-confirmed switch on had no patch or alias events. Source comparison identifies two concrete integration defects: the public WebKit OS allocator replaces guard pages with fixed mmap calls after reserving the JIT region, which discarded the entire origin in the old tracker; its separated W/X heap creates a shared alias before applying final RX/RW protections, which the old tracker rejected. These mechanisms are reproduced in a host regression test. The exact installed firmware path remains unverified.

Corrected partial origin removal and deferred alias readiness until successful complete host protection changes. Concurrent, failed, partial or unmap-overlapped changes invalidate rather than re-arm the pair. Only known shared origins, RX execution view, RW non-executable write view, and existing approved branch/return encodings are eligible. No new permissions or direct private-copy patch. Added selected/effective toggle, origin/candidate/activation and bounded missed-PC host mapping evidence to existing export.

Local JIT lifecycle / shared mapping / CAS test and 12 offline reporter tests passed. Both old rejection cases independently reproduced using the v0.3.11 header. Full CI test and build jobs passed; device result pending.

**Verified signed APK:** [Download v0.3.12 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52378009629/artifacts/18085521373). Sign in and extract the APK. Source `f0cbc78faff0488cadb0bd49681c71e1be997c68`, version `0.3.12-test.f0cbc78`, code 103029, package `dev.wenli767.ipaengine.experimental`, persistent signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` (matches v0.3.11). Verified archive and APK integrity, metadata and checksums. ZIP SHA-256 `060e3f871e1dca7560f066b5ca0f4f3f3187a76e450249c41b38554d34ef8328`; APK SHA-256 `932d2472c623abde628f69d377b234001a0c9fc5973396385913a42572ba6077`.

**Next action:** install over v0.3.11, leave new toggle and Performance logging enabled, restart, run one marked Tiny Town trial and export once. Verify effective toggle, shared alias candidate, protection activation, patch milestones and matched hot-PC VMA evidence; compare trap rate and frame delivery. If no eligible patch remains, use recorded mapping evidence rather than guess.

## v0.3.11 targeted JIT PAuth experiment

Active work: `work/v0.3.11-jit-pauth`. Based on v0.3.10; the v0.3.9 speculative memory changes stay reverted. Private S20 v0.3.10 trace: WebKit main actor 126 retained 11,888 sampled address-PAuth attempts (96.66% of selected instructions, ~48.7M extrapolated attempts), including 5,807 RETAB samples; 411 FJCVTZS samples. The main thread used ~83.4 CPU seconds in 108.64 seconds, ~62 seconds kernel and ~21.4 user. Hot PCs outside the shared cache suggest dynamically generated code, but JIT provenance was not recorded. See [experiment scope](docs/v0.3.11-jit-pauth.md).

Implemented opt-in JIT PAuth optimization (off by default; restart required). Only already-emulated authenticated branch/return opcodes in confirmed shared writable MAP_JIT aliases are eligible; no new executable mappings or protection relaxation, no change on address-PAuth-capable hosts. Existing diagnostics and Share logs remain. Local alias/CAS tests and 11 reporter tests passed. Device effect and alias coverage are unverified.

**Verified signed APK:** [Download v0.3.11 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52371098741/artifacts/18082596578). Sign in to GitHub and extract the APK. Source `6bb878fab48fd2258fcc4ddc71487cf9899ee964`, version `0.3.11-test.6bb878f`, code 103028, package `dev.wenli767.ipaengine.experimental`, persistent signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` (matches v0.3.10). Both CI jobs passed including native/Java compilation, tests, package and signer verification. Downloaded artifact ZIP and APK passed integrity and checksum verification. ZIP SHA-256 `2d39cb138adde45aeb5cd5c94148d6ba3c80471c9449f5b9176824cdb38656e4`, APK SHA-256 `45708699e9cfa92e9c230606bb3c77a5f7df00b313be17c7cb43ba6424cbd27c`.

**S20 device result (Dec 28, 2026):** signed v0.3.11-test.6bb878f, SM-G981U1/Android 13, 780×1568@2; preload and Performance logging on, overlay and GPU deferred release off. New recording 175.87 s, 127,835 records; guest partition zero recorded losses, six summary drops. No event 94 alias enrollment or successful patch in the entire capture. The export does not record the new toggle's selected/effective state, so activation cannot be confirmed from logs. WebKit main #127: 13,037 sampled address-PAuth attempts (~53.40M), 446 FJCVTZS; 94.35 CPU s over 125.71 s, 67.03 kernel and 27.32 user. Normalized PAuth estimates ~425k/s vs ~448k/s in v0.3.10 over their respective leader CPU sample spans. The dominant opcodes remain RETAB and authenticated indirect branches; hot PCs still outside the static shared-cache range. No positive evidence that the optimization ran.

Opening-to-manual-playable marker 54.94 vs 72.86 s previously. First 40 s after playable: 21.90 vs 47.27 delivered frames/s, p95 gap 102.13 vs 24.20 ms; estimated WebKit-main PAuth attempts/s 436k vs 408k. More touch activity in new capture (1,366 vs 261 kernel input reads overall) and new firmware-store traffic (~10.28 MB vs none), so these are not matched workload comparisons and delivered frames do not establish actual unique scene FPS. No thermal warning. No raw traces committed.

**Repeat S20 capture (Dec 28):** Owner confirms switch enabled for both trials and repeated after restart. Same signed build and device settings; 116.13 s, 96,826 records, no guest partition loss, three summary drops. Again zero event 94 enrollments or patch milestones. Busy WebKit main #121: 8,732 address-PAuth samples (~35.77M attempts, ~465k/s normalized across 76.99 s sampled leader span), 396 FJCVTZS, 58.93 CPU s (44.41 kernel, 14.52 user), 76.5% single-core utilization. Loading marker 63.57 s; no retained touch after 17.59 s, 28.87 delivered frames/s in first 30 s after playable vs 18.30 first v0.3.11 run and 45.53 v0.3.10; interactions differ. No firmware-store traffic or thermal warning. The user's restart did not produce any positive patch evidence; effective native startup state still not in the export.

**Next action:** inspect/record effective native startup state and actual executable mapping provenance for hot PCs, including why the MAP_JIT remap/alias path was not enrolled, before changing patch policy. No additional identical device trial needed. No raw traces committed.

## v0.3.10 ISA diagnostics

Active work: `work/v0.3.10-isa-diagnostics`. Owner reported no perceptible smoothness improvement in signed v0.3.9 on the S20. Restore v0.3.8 runtime memory behavior (remove the v0.3.9 sparse JIT alias and MADV_REMOVE backport), retaining earlier diagnostics, compatibility fixes, iDroid pin, package, signing and settings. See [v0.3.10 scope](docs/v0.3.10-isa-diagnostics.md).

Reanalysis of private v0.3.8 and v0.3.9 samples identified approximately 480,000 and 498,000 ISA handler attempts/s respectively in the busiest WebKit actor, extrapolated from 1/1024 measured updates over its retained summary span. These are not exact counts, do not identify the instruction, and do not establish causation or full signal cost.

Implemented randomized, bounded raw instruction/PC samples for selected guest and WebKit and main-thread user/kernel CPU split from existing /proc sampling. Existing Share logs and Performance logging controls; no new switch or root requirement. Local staging against pinned iDroid, native ring tests and 10 report tests passed. CI test and build jobs passed; signed APK downloaded and verified. Device execution and overhead are not yet verified.

**Verified signed APK:** [Download v0.3.10 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52365347768/artifacts/18079847313). Sign in to GitHub and extract the APK from the ZIP. Source `61ab8b71db45ec89148e21a1450ff08126f6923a`, version `0.3.10-test.61ab8b7`, code 103027, package `dev.wenli767.ipaengine.experimental`, persistent signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` (matches v0.3.9). CI package/signing/host checks passed; downloaded artifact and APK ZIP integrity checked; archive SHA-256 `6147c28b49978cccf62f95284f4f1c979754c70ed1f79365c4fcfc9376001787`, APK SHA-256 `d06c9eaa2df9da120b1de47c73ed3355cc778d906f51dab39dad9218714f0095` (matches manifest).

**Next action:** Install the signed experimental build over the previous version, then perform one marked Tiny You run with Performance logging on, recording completed loading and both slow zoomed-out and smoother zoomed-in movement. Export once. Compare instruction distributions, estimated in-handler CPU and leader user/kernel CPU split in those intervals. No speculative optimization until attribution.

## v0.3.9 upstream performance

Active work: `work/v0.3.9-upstream-performance`. Baseline is signed v0.3.8-test.769995e; iDroid remains pinned to v0.11.0. See [source audit and scope](docs/v0.3.9-upstream-performance.md). This revision completes the applicable WebKit sparse JIT memory backport; it is not a verified gameplay fix.

**Verified signed APK:** [Download v0.3.9 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52360024825/artifacts/18076898387). Sign in to GitHub and extract the APK from the ZIP. Source `ec9a9103e96089453da01c509a2362a8d9453750`, version `0.3.9-test.ec9a910`, code 103026, existing experimental package and signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. CI test and build jobs passed, including persistent signing verification. Downloaded ZIP SHA-256 `a788a5be4487426534d46a4778ee6d90f077c532eba98379c604a6e72d81e7d8`, APK SHA-256 `539f23cdc6ccebd6f7d2d9fb88b049566d97b2d4c79f7de3a00e9b973bd6ea39`; both integrity checks passed. Owner subsequently reported no perceptible smoothness improvement; see v0.3.10 handoff.

**Superseded next action:** proceed with the v0.3.10 focused diagnostic build.

## v0.3.8 GPU memory diagnostics

[Download v0.3.8 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52354069924/artifacts/18075850429). Sign in to GitHub and extract the APK from the ZIP. GitHub Actions compiled and verified `0.3.8-test.769995e`, version code `103025`, with the existing experimental package and signing certificate. APK SHA-256 `0104b8fe400b1df02ee347c55aa0f58980a718c59ee1df3a8190fd9a4b8b135a`. Package verification confirmed both the Vulkan shim sampler and the Android surface-pool sampler. The regression suite passed, and the artifact was retrieved successfully. Both measurements were subsequently verified on the S20 in the marked capture below.

This test build records driver-reported Vulkan allocations or heap estimates and live shared-surface pool occupancy in the existing recorder. The Tiny You markers and current performance diagnostics share the same timeline and export.

**S20 capture (Dec 28):** 144.24 s, 111,692 records; no overwrites or missing records, seven summary writes dropped. Driver allocation-report mode worked for all 137 samples, with no reported allocation failures or tracking losses. Peak Vulkan allocation 424.8 MiB, minimum reported budget 2,492 MiB; shared surface pool sampled peak 145.2 MiB of 1,024 MiB, no retiring bytes. No low-memory samples; GPU busy max 59.07% in valid samples. Mark opening 19.89 s and playable 59.59 s (39.70 s), but owner clarified that another loading phase began near that marker and assets were incomplete. A 14.06 s matching compositor submission and Android frame-delivery gap spans 56.29–70.36 s, with resumed delivery 50.47 s after opening; actual completion not marked. A WebKit main thread used 12.45 CPU-seconds across 13 samples during that gap, last CPU 7 at all samples (fastest policy), and remained busy during smoother play. The marker does not prove a full load or unique rendered FPS. Owner reported improved movement when zoomed in. Cache retained, unlike prior run, so load times cannot establish a version speedup. No raw trace committed.

## v0.3.7 diagnostics

[Download v0.3.7 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52254438454/artifacts/18033766615). Sign in to GitHub and extract the APK from the ZIP. GitHub Actions compiled and verified `0.3.7-test.5b76296`, version code `103023`, with the existing experimental package and signing certificate. APK SHA-256 `d2f30326f487c94bb365aab8d12d35616c2ee25a90566d0110fa1a2da364904f`. The artifact is downloadable. The build passed the native ring and GPU release safety tests, eight reporter tests, and APK packaging and signing checks. Device availability and capture overhead have not been measured on the S20.

The recorder preserves one boot under the existing 32 MiB cap, with Tiny You opening/playable markers, main-thread and device scheduling observations, GPU queue and execution measurements, resource counters and explicit availability indicators in the same Share logs export. This is a diagnostics build. App-internal call stacks, exact visible scene updates and counters inaccessible to the app remain outside its coverage.

### S20 marked capture

Build `0.3.7-test.5b76296`, Galaxy S20 SM-G981U1 on Android 13, 780×1568@2, preload and Performance logging on, overlay and GPU deferred release off. The 181.87 s capture retained all main partitions with no overwritten or missing records and two dropped summary writes. Tiny You opening and playable markers were 22.810 s and 88.044 s since recorder start, giving a manually marked 65.23 s load. No raw trace or personal data is checked in.

- The early Frenzy window from board-ready to the opening marker delivered 172 frames in 10.64 s. Frenzy's process read about 131 MB and wrote about 47 MB between its retained samples. The GPU cache had reset at startup and 56 pipeline create requests were recorded in the early window. The busy WebKit process appeared after the opening marker. Early Frenzy performance and sustained Tiny You gameplay must be evaluated separately.
- Android UID traffic received about 6 MB during the marked load, with multiple bursts. The firmware store counter stayed flat. A WebKit process's main thread used 47.44 CPU-seconds over 63.15 sampled seconds. Aggregate network and CPU activity do not identify what the playable state was waiting on.
- Tiny You delivered 58.1 frames/s from 88.04–98 s and 10.1 frames/s during substantial touch activity from 98–133 s. During the slow stretch, valid GPU busy windows reached at most 32.4%, compositor command execution p95 was 14.17 ms, and frequently observed host publication-to-GPU-start latency was p95 3.36 ms. The evidence places the sustained delivery slowdown upstream of sustained GPU execution saturation. The same WebKit main thread used 30.42 CPU-seconds over 34.75 sampled seconds. It was also busy during the faster stretch, so high CPU alone does not establish causation. The delivery drop preceded Android reporting thermal severity 3, and delivery recovered partly with severity 3 still active.
- GPU busy windows, Android UID byte counters and main-thread scheduling counters were confirmed available. GPU frequency, GPU mapped memory and system PSI were unavailable. The Android sampler used 8.81 CPU-seconds over the capture (median 46.1 ms per poll), excluding native instrumentation. Total on-device ON/OFF overhead remains unmeasured.

**Next action:** Attribute the WebKit main thread's CPU work and find the upstream dependency that changes when Tiny You's delivery falls, using the faster interval as a control before selecting a fix.

## v0.3.6 logging experiment

[Download v0.3.6 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52246704555/artifacts/18030082251). Sign in to GitHub and extract the APK from the ZIP. Build `0.3.6-test.a7508c1`, version code `103021`, uses the existing experimental package and signing certificate. GitHub Actions verified the APK signature, bundled GPU host and package. APK SHA-256 `5dc51d7ce4f79666cd06a4ad5a124e5886d97e75adb1bfbc8d10611d3fa81de9`. The **Logging** switch applies after stopping IpaEngine and reopening the app. No on-device result yet.

The local desktop reporter matches compositor queues and links relayed frame packets by unique sequence and timestamp. Its six tests passed. The existing `ca201e5` S20 capture, with logging enabled, has 14–19 delivered frames per second for 11 consecutive seconds, followed later by about 60 per second for eight seconds. The compositor's submission rate tracks both stretches. Measured GPU command execution is about 14–15 ms at p95 in both, and Android frame application after receipt is under 0.03 ms at p95. The slowdown is already present in the cadence of compositor submissions. The capture does not isolate its cause. The reporter fix is local and no raw capture has been checked in.

**Next action:** Run the same Frenzy scene on the S20 with Logging on and off, restarting IpaEngine between runs. Compare sustained gameplay speed under the same settings.

**Active experiment (Dec 27, 2026):** [work/v0.3.4-gpu-release](https://github.com/wenli767/IpaEngine/tree/work/v0.3.4-gpu-release), exact build source [9063a45](https://github.com/wenli767/IpaEngine/commit/9063a45792051e95e579f381fe9d8a599b9afa31), based on [v0.3.3 handoff](https://github.com/wenli767/IpaEngine/blob/d287c20e088e148887ae97e6ce8fbbb2d3356d20/PENDING.md). Frenzy reaches persistent login on S20 SM-G981U1 (Snapdragon 865, Android 13; iOS 27.2.1/24B156 in prior trial); camera response remains unresolved. The owner tested the signed v0.3.4 build on the S20 in both modes on Dec 27; no publication.

The [reviewed v0.3.4 plan](docs/v0.3.4-gpu-release-plan.md) records the v0.11 source match, host-only iDroid #3891 backport, opt-in release switch and bounded timing counters. iDroid remains pinned at 4dd8a9ade0fcb81839612122e55c1730877cf5cc. #3892 and protocol migration remain out of scope. The synchronous control still shares upstream allocator/diagnostic changes with the deferred path; not byte-identical to v0.3.3.

## Verified signed APK

[Download v0.3.4 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52211664302/artifacts/18016413172). Sign in to GitHub and extract the APK from the ZIP. [Run 52211664302](https://github.com/wenli767/IpaEngine/actions/runs/52211664302) passed pinned staging, allocator tests including synchronous fallback, fwprep/slim and keyboard/trace/updater checks, Android host linking against the original v0.11 library, native/Java build, packaged host/library/helper verification, package and persistent signing. Downloaded the artifact; both archive and APK checksums match, ZIP/APK integrity and host marker verified. Version 0.3.4-test.9063a45, code 103017, package dev.wenli767.ipaengine.experimental, SHA-256 signer ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb (same as v0.3.3). APK SHA-256 90595bd5efef728b2d18ef407b20ba48c111f1a3ebe5fff63226be0b2ac59d4d; ZIP SHA-256 4c592949266ddbef197e99ffaa56708deee7964f347099584bf240952f81f6e5. Device installation and both modes are confirmed by the two private log exports. No perceptible gameplay improvement or broader stability claim is established.

## S20 off/on result (Dec 27, 2026)

Two private ordinary exports (21:57:01 off, 21:59:15 on), both 0.3.4-test.9063a45 / SM-G981U1 / Android 13, 780x1568@2, preload and performance overlay on, keyboard trace off, Turnip, in-place cached surfaces. Host startup markers verify defer_requested=0/1 and metrics=1, not just selected preference. Owner reports possibly faster 3D loading with on, but essentially the same gameplay lag.

| Measured | Off | On |
|---|---:|---:|
| Board startup to content state 2 (not the in-app 3D load) | 5.698 s | 3.957 s |
| Sampled GPU-host free calls completed/started | 77/77 | 64/64 |
| Deferred calls | 0 | 61 |
| Cumulative completed free-call time | 56.312 ms | 13.052 ms |
| Mean completed free-call time | 0.731 ms | 0.204 ms |
| Max completed free-call time | 9.118 ms | 5.849 ms |
| Observed display-stage releases waits/drops | 0/0 | 0/0 |
| New lazy-store fills during final runtime | 57 | 2 |

No claim of matched workload or statistically established speedup: the on trial followed off (warmer cache), was shorter, and the in-app game loading interval was not marked. The off host had 23 swap requests in a 5.4 s sampled interval with no free calls; on had a 5.0 s interval with neither swaps nor free calls, and a display interval of one delivered frame in 7.18 s. These long gaps persist even without new completed free calls, with no outstanding started/finished imbalance at samples. Deferred release reduces measured free-call overhead but this experiment does not support it as the primary cause of multi-second stalls. Display delivery is not unique scene FPS; ~60 delivered frames can contain unchanged content. Off/on whole-session frame rates are not comparable due to duration and activity differences. Lazy-store fills were small/current intervals and did not overlap the sustained on freeze (last new fill 21:57:46); exact in-app loading reason remains unknown. No raw traces committed.

## v0.3.5 implementation

The experimental branch `work/v0.3.5-performance` implements the first integrated recorder from the [reviewed plan](docs/v0.3.5-implementation-plan.md). See [logging](docs/logging.md#performance-logging-in-v035-experimental) for its settings, format, attribution and capability limits. The pinned overlay stages successfully. Local tests passed for the v0.3.4 GPU release regression, the fixed performance ring (concurrent writers, signal and fork, wrap, stale mappings) and the desktop reporter (queue and direct display joins, sparse submissions and missing renderer identity). A synthetic x86-64 write loop is not an Android frame-pacing overhead measurement.

## Verified v0.3.5 experimental APK

[Download v0.3.5 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52234900061/artifacts/18025787578). Sign in to GitHub and extract the APK from the ZIP. [Build ada8762](https://github.com/wenli767/IpaEngine/commit/ada8762a0ebf379c055986f8a0692b15d0e46a60) passed pinned staging, native and Java APK builds, GPU host/library packaging, existing firmware and keyboard regressions, and the recorder's ring and parser tests. The downloaded artifact ZIP and APK both passed checksum and ZIP integrity checks. The APK contains the enrolled GPU host and Android recorder and retains the fork updater. Version `0.3.5-test.ada8762`, code `103018`, package `dev.wenli767.ipaengine.experimental`, signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` (matches the signed v0.3.4 build). APK SHA-256 `989b3f5fed71a504cf55930d3d171bc2a0a8befdfb453044af9f30fd8d0df4cc`.

## S20 v0.3.5 reproduction (Dec 28, 2026)

The owner reported substantially smoother Frenzy gameplay with residual lag. The private export confirms signed test build `0.3.5-test.ada8762`, SM-G981U1, `780x1568@2`, preload and Performance logging on, GPU deferred release and the performance overlay off. The cache reset path ran at startup. Earlier v0.3.4 trials had the overlay on, so the reports do not establish the cause or magnitude of the improvement.

Within the 25.66 s span from first to last retained touch, Android application of hardware frames had a 117.5 ms p95 gap, 69 gaps over 100 ms and a 784.7 ms maximum. The same longest gap occurred at the GPU host's delivery boundary before Android received the next frame. The earlier 265.00–291.69 s interval with no retained touch records also had a 662.6 ms gap. Across the retained hardware frames, Android receive-to-apply p95 was 0.023 ms. Touch outbox and socket write p95 were 0.64 and 0.14 ms, with zero rejected touches or write errors. The biggest delivery gaps typically had sparse GPU submissions, short observed GPU work, and no overlapping long swap or GPU block release call at the measured boundaries. Firmware-store fetched bytes stayed flat in the retained interval. The Android transport, compositor and store timings do not show a matching stall in the worst gap.

The recorder exported successfully but overwrote 8.96 million guest records and retained roughly the final 6.4 s of that partition. It also lost GPU host/client/queue identity and display peer records, so the sparse queues cannot be attributed to Frenzy or used to distinguish guest frame production from a host-side submission stall. There is no controlled S20 measurement of recorder overhead and no measured visible scene cadence. No raw logs or device identifiers beyond the model are checked in.

## v0.3.5 retention revision

The owner chose one saved boot with a 32 MiB cap. The revised recorder separates attribution and interval summaries from the raw rolling tails, reduces repetitive guest compatibility events and retains detail and slow spans within separate quotas. The original v0.3.5 export format remains readable. Local sustained-volume tests preserve the identity journal while intentionally wrapping the GPU ring and simulating over nine million guest attempts. No device measurements were available when this revision was built; see the subsequent S20 retention-revision capture below.

## Verified retention revision APK

[Download v0.3.5 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52239488795/artifacts/18026853211). Sign in to GitHub and extract the APK from the ZIP. The signed retention build is `0.3.5-test.ca201e5`, version code 103019. GitHub Actions passed source staging, native and Java compilation, the retained identity stress test and report regression checks. The downloadable ZIP and APK checksums, package, and signing certificate were verified. The signer and package match the first v0.3.5 build. APK SHA-256 `bb4fae69532f16921e9aafec4b1d1650e7839ee7592044f92d45d4451bacb810`.

## S20 retention-revision capture (Dec 28, 2026)

The owner supplied one ordinary export from signed build `0.3.5-test.ca201e5` on SM-G981U1 / Snapdragon 865 / Android 13. Performance logging and preload were on; FPS overlay, GPU deferred release and keyboard tracing were off. The boot spans about 224 s and contains 154,251 performance records. The 32 MiB recorder retained all core partitions with zero overwritten or missing records; six interval-summary writes were dropped. The export is 9.56 MB uncompressed.

The capture confirms that Android touch delivery is not the main bottleneck: 3,511 touches reached the guest panel path, touch outbox residence was p95 0.58 ms (max 2.63 ms), socket writes p95 0.12 ms (max 0.83 ms), with no rejected touches or write errors. Android receive-to-apply latency was p95 0.027 ms (max 5.15 ms), with 9,114 frames received and applied and no recorded frame drops. Nevertheless, delivered-frame gaps were p95 50.8 ms, p99 131 ms and max 2.465 s.

The owner’s 10.13 s touch pause is present (last UP at 197.747 s, next DOWN at 207.874 s). During the subsequent movement, two delivered-frame gaps reached 910 ms and 953 ms. The high-volume GPU queue owned by process identity 46 (role: compositor/board) had matching 895 ms and 939 ms submission gaps. Earlier commands had completed before those gaps; recorded GPU command execution was p95 14.66 ms and max 26.23 ms. Guest process 46 also had overlapping Mach IPC waits of 881 ms, 932 ms and 1,648 ms. This points to guest-side IPC/frame production stalls rather than Android touch transport or a GPU command remaining in flight. The recorder does not identify the waiting thread or Mach IPC destination, so the precise dependency remains unknown.

Thermal status reached Android SEVERE (3) at about 167 s and remained there; this may compound later stalls, but similar queue/IPC gaps also occur earlier at lower thermal states. A WebKit-class process accumulated about 229 CPU-seconds over 195 s before exiting; its exact role in Frenzy is not identified. Store prefetches and one transient CDN timeout occurred during startup; no continuing store-byte activity is recorded during the late stalls.

**Analysis limitation found:** the offline reporter excludes role 6 from its queue-candidate analysis, so it misses the compositor/board queue that aligns with the display gaps. Its direct relay join also assumes the display peer identity matches the GPU-host process identity; those identities differ in this capture. The raw records allow a manual sequence join, but the automated report does not currently expose it. No gameplay fix or thermal-throttling cause is established.

## One next action

Fix and regression-test the offline performance reporter’s compositor/board queue attribution and display-relay identity join, then re-run it against this existing capture. Use the resulting thread/process evidence to decide whether a narrowly targeted per-thread Mach IPC trace is needed. Do not rebuild the APK or change GPU behavior until that attribution is trustworthy.

