# IPAEngine performance handoff

**Current work:** [v0.3.5 performance diagnostics handoff](https://github.com/wenli767/IpaEngine/blob/work/v0.3.5-performance/PENDING.md). The remainder of this page records the v0.3.4 baseline and earlier planning.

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

## One next action

**v0.3.5 planning:** The [integrated performance logging plan](docs/v0.3.5-implementation-plan.md) was revised at [6e99721](https://github.com/wenli767/IpaEngine/commit/6e9972195d21a5f669bfd6566da790efad57fd8a) to address technical review F-1–F-6: command-buffer execution and observation timing, CPU compatibility/fault overhead, actual input/native display pipeline, correlated attribution and minimum evidence, shader cache behavior, and safe bounded lifecycle/overhead. These findings are addressed at the planning level only. Keep regular Share logs and separate detailed Record logs, and default GPU block release and performance logging OFF. No v0.3.5 code, APK or device results exist; await owner authorization to implement the revised plan on the experimental branch. No speculative performance patch or #3892 escalation.
