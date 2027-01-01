# Graphics, high FPS stutter and input lag

[Routes](INDEX.md) · [Build identity](compatibility.md#build-identity) · S20, December 27–31, 2026

**Finding.** Android applied many frames quickly once received. Long gaps often started before the next board submission. No validated count of distinct Tiny You scene changes exists. Separate scene generation, board composition, GPU submission/completion, host presentation and Android application.

## 30 FPS limit and 30 Hz

Standalone 0.3.17 `2930386`, December 31. Owner reports no improvement with `--refresh 30`. Boot argument acceptance and actual cadence were unverified. Owner reported restoring Auto and default performance policy while enabling preload. Small possible smoothing afterward cannot be assigned to the cap. [Original commands and rollback](../s20-adb-performance-experiments.md#completed-experiment-guest-30-hz-limit).

## Standalone and hardware acceleration

December 30 short captures show `Turnip, YES` and `libvulkan_freedreno.so` on the physical Adreno 650, 1170×2352 @3. The first system-driver attempt failed. RenderBox defaults to CPU on Turnip while other GPU paths remain available. Guest translation and drawing can still use CPU. [Host and guest measurements](scheduling-ipc.md#guest-and-host-cpu).

The 22:11 boot delivered ~14–30 to ~60 FPS in visible windows. Active gaps of 2.359, 3.119 and 1.116 s occurred at 22:23:30, 22:24:43 and 22:26:08. The ~460.8 s gap after 22:27:33 was a hidden SurfaceView. Android receive-to-apply p95 0.033 ms, board command p95/max 18.6/29.6 ms. See [specific page waits](loading.md#lazystore-and-preload) and [prior handoff](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/PENDING.md).

## Delivery and input experiments

| Build | Observation and limits |
| --- | --- |
| 0.3.3 `d9b91f6` | Owner reported ~5 FPS camera response. One host interval delivered 120 frames in 24.57 s. Visible stutter also occurred with ~60 reported FPS. |
| 0.3.4 `9063a45` | Deferred GPU block release off/on confirmed. Mean free-call time 0.731→0.204 ms, cumulative 56.312→13.052 ms. Board startup 5.698→3.957 s. Warmer second run, no game load marker. Owner felt perhaps faster loading but same lag. Multi-second gaps occurred without frees. |
| 0.3.5 `ada8762` → `ca201e5` | Owner felt smoother play on the first capture, with changed overlay/cache conditions. Still 69 gaps >100 ms during 25.66 s of input, max 784.7 ms. Revised capture 9,114 received/applied, max gap 2.465 s, apply p95 0.027 ms. 3,511 touches, outbox/write p95 0.58/0.12 ms, no rejected touches or write errors. |
| 0.3.7 `5b76296` | 58.1 delivered FPS then 10.1 during substantial touch activity. GPU busy max 32.4% in slow stretch. Command p95 14.17 ms, publication to GPU start p95 3.36 ms. |
| 0.3.8 `769995e` | Tracked Vulkan peak 424.8 MiB vs minimum reported budget 2,492 MiB. Surface pool 145.2/1,024 MiB, no allocation failures or low-memory samples. GPU busy max 59.07%. Owner saw easier movement zoomed in. No sustained GPU or allocation limit shown in this run. |
| 0.3.13 → 0.3.14 | Two 0.3.13 runs had 5/25 gaps >100 ms in first 20 s, maxima 381/531 ms. 0.3.14 first and second 20 s had 4/8 severe gaps reaching 322/503 ms. |
| 0.3.15–17 | 0.3.15 max ~2.64 s over the wider capture, 2.172 s within the first 40 s. First/later 20 s delivery 32.10/56.00 FPS in 0.3.16 vs 15.15/15.90 in experimental 0.3.17. Gaps >100 ms 11/6 vs 35/29. Worst 4.049 s gap included no new board submission until near its end, followed by ~2 ms GPU work. Apply p95 0.03 ms, GPU command p95 18.09 ms, busy p95 47.96%. Cache reset and interactions differed. |
| 0.3.18 | During the 109.998–112.874 s host send gap WebKit completed 1,395 GPU commands, compositor one. One present, zero reported drops or release waits. Other GPU traffic can continue while visible delivery stops. Check guest SwapEnd → enqueue → show_swaps dequeue → wait/release → kPresent before attributing the entire gap to one stage. |
| 0.3.22–24 | 0.3.22 measured 1,473 WebKit selector buckets, nine calls >16 ms, all WaitCompletions. Async rings and JS remain unobserved. 0.3.23 early/later 20 s delivery 20.6/47.35 FPS. 0.3.24 20.80/58.40 with 41/2 gaps >100 ms. |
| 0.4.0 `7ea23b1` | iDroid 0.13 migration fragmented Actions, Buy, Build, Work and Style icons. First 5 s 11.4→2.6 FPS, first 34 s 14.65→12.74 vs experimental 0.3.17. GPU busy 29.2→8.6%, worst pause 4.05→1.28 s. Thermal status 5 reached 5.34 s after Playable. Owner saw no net improvement. |

Sources — [early captures](https://github.com/wenli767/IpaEngine/blob/d287c20e088e148887ae97e6ce8fbbb2d3356d20/PENDING.md), [0.3.4–17 results](https://github.com/wenli767/IpaEngine/blob/7659f7814ccd7861984f4ae0b324bfae3aa395b0/PENDING.md), [v0.3.18 and v0.4.1 forensics](https://github.com/wenli767/IpaEngine/blob/166e25cba5af4b45f50a5f37319d9276b3ab4ede/docs/v0.3.19-existing-capture-forensics.md), [0.3.22–24 results](https://github.com/wenli767/IpaEngine/blob/f23d9afce7ef9b641036f860370e6d4284018fb3/PENDING.md), [migration](https://github.com/wenli767/IpaEngine/blob/f17647d7b2e128b13b5a5fe1609dbe52030ec695/PENDING.md). See [IPC waits](scheduling-ipc.md#waiting-and-policy).

## Graphics regressions

- 0.3.20 account report lists six WebKit GPU aborts for `path_blit_frag_lph` and a later illegal-instruction relaunch. Linkage is unproved. 0.3.22 and current 0.3.24 lacked that abort. The three aborts in 0.3.24's previous boot predated publication.
- 0.3.24 `b4e8cc3` reached interactive Tiny You via Turnip. Samsung Vulkan 1.1.128 failed the normal 1.3 gate before any adapter attempt. 0.3.25 `b06b3ca` explicitly tried System with `--adapt`. Missing shaderInt64, timeline semaphores and descriptor indexing prevented use. Turnip 27.0-devel succeeded. Three active WebKit GPU aborts linked to `path_blit_frag_lph` requiring three dual-source attachments with one available. Owner also reported zoom and [menu reload](loading.md#menu-reload). No measured link to those taps.
- 0.3.26 `d96498b` introduced 0.13 host/translator binaries. A 1 GiB host ceiling refused a 16 MiB block. Frenzy aborted with `Error creating mps kernel: q=0`. The released 0.3.27 `70a5c09` with 2 GiB dma-buf pool lost that limit error but still aborted twice in the current boot. Distinguish this build from the separate proposed GPU revert branch.
- 0.3.28 `630c9f6` verified store startup. Brief current boot lacked the earlier MPS exception. 0.3.29 `002502c` matched guest components but still displayed black content with 36 successful presents and no current MPS abort. L008 IOSurface requested offset 0x160000 and row 0xd8000 inside total size 0xd8000. Bounds rejection is valid and also appeared on interactive 0.3.24. No evidence supports bypassing it.
- 0.3.30 `adb9b3ae` restored all 14 graphics entries byte-for-byte from 0.3.24 while retaining the 0.3.29 kernel, panel, relay and fwprep. Owner subsequently reported loading with menu reloads. No controlled acceptance or root cause established.

Evidence — [original capture summary](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/performance/local-account-findings.md#4-graphics-frame-pacing-and-input-transport), [driver test](https://github.com/wenli767/IpaEngine/blob/b3924eadc2dd7a47d84b49533018fafdd1747a39/PENDING.md), [0.3.26 failure](https://github.com/wenli767/IpaEngine/blob/87c8add3cf45a19f6912eec6115e86c46300d189/PENDING.md), [0.3.27 device test](https://github.com/wenli767/IpaEngine/blob/8666779c46d7271e102c55b29e93876e9bdab50d/PENDING.md), [recovery and boot chronology](https://github.com/wenli767/IpaEngine/blob/9548d8093851b3db43fd7f2c2675374c67d3e4aa/PENDING.md). See [separate Performance Edition reboot warning](compatibility.md#performance-edition) and [hosted WebGL limits](../github-hosted-android-testing.md).
