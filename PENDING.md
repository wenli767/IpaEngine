# IPAEngine performance handoff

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

The owner chose one saved boot with a 32 MiB cap. The revised recorder separates attribution and interval summaries from the raw rolling tails, reduces repetitive guest compatibility events and retains detail and slow spans within separate quotas. The original v0.3.5 export format remains readable. Local sustained-volume tests preserve the identity journal while intentionally wrapping the GPU ring and simulating over nine million guest attempts. No device measurements of this revision are available yet.

## Verified retention revision APK

[Download v0.3.5 APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/52239488795/artifacts/18026853211). Sign in to GitHub and extract the APK from the ZIP. The signed retention build is `0.3.5-test.ca201e5`, version code 103019. GitHub Actions passed source staging, native and Java compilation, the retained identity stress test and report regression checks. The downloadable ZIP and APK checksums, package, and signing certificate were verified. The signer and package match the first v0.3.5 build. APK SHA-256 `bb4fae69532f16921e9aafec4b1d1650e7839ee7592044f92d45d4451bacb810`.

## One next action

Install the updated experimental APK over the first v0.3.5 build and run one ordinary S20 capture. Confirm renderer/queue attribution survives the run and assess the remaining lag before choosing a gameplay change. Device results for this revision are pending.
