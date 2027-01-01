# Tiny You loading, firmware storage and menu reload

[Routes](INDEX.md) · [Build identity](compatibility.md#build-identity) · S20, December 27–31, 2026

**Scope.** Track initial loading, later demand-page stalls and menu-triggered reloads separately. The owner paused the fetch investigation. Resume only if new evidence changes that decision. App shell `contentState 2`, first frame delivery, a manual Playable tap and complete interactive game readiness can occur at different times.

## Marked load and compiler activity

Times below are Opening → Playable in seconds, unless marked invalid. Each comes from an individual capture. Cache state, interaction and temperature varied. Owner estimated under five seconds on native iOS.

| Build | Time | Evidence and limit |
| --- | --- | --- |
| 0.3.7 `5b76296` | 65.23 | GPU cache reset, Android UID ~6 MB received, firmware counter flat within the window. |
| 0.3.8 `769995e` | 39.70 incomplete | Assets missing, loading icon returned. Delivery resumed ~50.47 s after opening across a 14.06 s gap. Actual completion unmarked. |
| 0.3.13 / 0.3.14 | 35.318 and 40.271 / 39.875 | Multiple runs still slow after verified PAuth activation. |
| 0.3.15 / 16 / experimental 17 | 37.87 / 40.91 / 45.56 | MTLCompilerService CPU ~36.71 / 21.42 / 37.16 s. The last spans 35.23 s of sampled loading, with zero compiler CPU delta in first 40 s after Playable. The 0.3.17 shader cache reset while 0.3.16 retained it. |
| 0.4.0 / integrated 0.4.1 | 38.30 / 39.792 | 0.4.0 compiler CPU 23.11 s and ~111 MB firmware fetching before opening. 0.4.1 `d713ffb` had 16 of 87 compiler inbound intents after Playable. |
| 0.3.18 / 0.3.20 | unavailable / invalid | 0.3.18 lacked markers. Owner reported an error and repeated Playable taps in the 0.3.20 session. Do not assign the times from other sessions. |
| 0.3.21 `243faff` / 0.3.22 `fa9d56a` | 42.830 / 62.788 | The later 0.3.22 analysis records both, superseding the initial 0.3.21 build-only checkpoint. See crashes below. |
| 0.3.23 `4c36104` / 0.3.24 `b4e8cc3` | 40.216 / 49.831 | 12.663 s WebKit.Networking reply wait on 0.3.23. No verified dependency connecting it to playable readiness. |
| 0.3.25 `b06b3ca` | unavailable | No markers. Aggregate shader translation (~13.46 s) cannot substitute for game load duration. |

Experimental 0.3.17 had 61 matched compiler inbound queue edges, 54 loading and 7 later. Median/p95/max queue residence 0.051/0.742/4.872 ms. Fast receipt leaves service, reply, client wake and actual scene readiness unresolved. The second account also floated disabled Core Animation precompiled pipelines. No matched critical path was supplied. Five previously reviewed marked loads had no logged firmware fetches inside the marked intervals.

Evidence — [early measurements](https://github.com/wenli767/IpaEngine/blob/7659f7814ccd7861984f4ae0b324bfae3aa395b0/PENDING.md), [0.13 migration](https://github.com/wenli767/IpaEngine/blob/f17647d7b2e128b13b5a5fe1609dbe52030ec695/PENDING.md), [v0.3.18 and v0.4.1 forensics](https://github.com/wenli767/IpaEngine/blob/166e25cba5af4b45f50a5f37319d9276b3ab4ede/docs/v0.3.19-existing-capture-forensics.md), [five-window audit](https://github.com/wenli767/IpaEngine/blob/166e25cba5af4b45f50a5f37319d9276b3ab4ede/PENDING.md), [0.3.21 and 22](https://github.com/wenli767/IpaEngine/blob/1fcaedd0aff977249bfa024f296542650d30be92/PENDING.md), [0.3.23 and 24](https://github.com/wenli767/IpaEngine/blob/f23d9afce7ef9b641036f860370e6d4284018fb3/PENDING.md), [0.3.25](https://github.com/wenli767/IpaEngine/blob/b3924eadc2dd7a47d84b49533018fafdd1747a39/PENDING.md).

## LazyStore and preload

- 0.3.2 `64e493f`. Preload took ~3 s. A later ~7 FPS interval had no completed store activity. [Source and sessions](https://github.com/wenli767/IpaEngine/blob/d287c20e088e148887ae97e6ce8fbbb2d3356d20/PENDING.md).
- The account import associates a lost `LazyStore.start` call with the 0.3.20 reset. Direct audits establish it missing in 0.3.24 and 0.3.27. Official 0.3.0 called it before guest startup. A stale socket or log was insufficient evidence of service availability, and 0.3.27 had active WebParts connection refusals.
- **0.3.28 `630c9f6` verified repair.** Current kernel attached to the socket, a fresh start and five successful 16 KiB dyld reads were logged, with zero current WebParts failures. 0.3.29 also connected. 0.3.30 retained the repair. No proof that missing service caused all previous crashes, MPS errors or reloads. [0.3.27 failure](https://github.com/wenli767/IpaEngine/blob/8666779c46d7271e102c55b29e93876e9bdab50d/PENDING.md) · [0.3.28 readback](https://github.com/wenli767/IpaEngine/blob/c39cff64dcdccc64fc870dde95edb8a11f040d86/PENDING.md) · [recovery](https://github.com/wenli767/IpaEngine/blob/9548d8093851b3db43fd7f2c2675374c67d3e4aa/PENDING.md).
- Standalone 0.3.17 `2930386`. Service active with preload off December 30. The first two [visible stalls](graphics.md#standalone-and-hardware-acceleration) coincided with blocking WebKit requests for emoji font and dyld pages (~0.6–1.14 s each). Other failed remote reads lacked a timing match. This is specific to those stalls.
- December 31. Owner reported restoring Auto and default Android power and enabling preload together. Possibly marginally smoother. XML confirmed `preload=true`. Interaction requested 58 then 36 missing ranges, with completion shown only for the second. Its four batches downloaded 14.2 MB for 23.9 MB of files in 10 s. Earlier keyboard, symbols and web summaries showed 208.5→2.5 MB in 19 s, 261.4→10.1 MB in 24 s and 389.8→77.6 MB in 84 s. All four completion summaries reported zero failures. `0 0 425984 0 1` indicated an ended session with 416 KiB, insufficient to infer total coverage. [Original readback](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/s20-adb-performance-experiments.md#december-31-preload-follow-up) · [store design](../lazy-store.md).

## Performance Edition I/O

The [second account’s perf.2 summary](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md#9-loading-disk-reads-webkit-crashes-and-memory-lifecycle) reports 3,602 demand reads (~65.9 MiB) and 1,392 prefetches (~87.7 MiB) in one run. Two intervals lasted ~18.93 s with 17 frames and ~18.56 s with one frame. Seven helper SIGKILLs were associated with an earlier boot. The ZIP ended abruptly. No synchronized dependency links these reads or prior exits to the long gaps or the [S20 reboot](compatibility.md#performance-edition). These counts belong to the Performance Edition, outside the standalone preload test.

## WebKit crashes

0.3.22 recorded WebKit.Networking and WebContent SIGILL at different nonzero PCs with actual word `0x00000000`. The [second account](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md#7-rendering-vulkanturnip-webkit-iosurface-and-frame-pacing) cites `0x19d7488a4` as one recurring address. The instruction word was zero, distinct from a PC of zero on perf.3/4. Replacement processes appeared ~17–18 s after Opening. A similar prior 0.3.20 failure was documented. The crash contribution and indirect target origin remain unproved. No evidence assigns these to PAuth.

The libobjc zero-IMP guard for processors lacking LSE2 is a separate lead. The 0.3.23 inspector returned unknown at its 64-file cap. 0.3.24 read 248,400 bytes in subcache .01 but returned unknown with zero ranges. Inspector and patcher had different matching and mapping rules. Neither presence nor absence of the guard is established. The current 0.3.23 and 0.3.24 boots lacked those WebKit SIGILLs. Keep earlier logs and Highway Afterglow crashes separate. [crash analysis](https://github.com/wenli767/IpaEngine/blob/1fcaedd0aff977249bfa024f296542650d30be92/PENDING.md) · [inspector audit](https://github.com/wenli767/IpaEngine/blob/f23d9afce7ef9b641036f860370e6d4284018fb3/docs/v0.3.24-implementation-audit.md).

## Menu reload

Owner reported a UI tap could reset Tiny You within Frenzy on later builds. 0.3.25 had a single outer Frenzy launch and [WebKit GPU failures](graphics.md#graphics-regressions), without tap-to-crash evidence. The later owner report on 0.3.30 confirms the game loads but the menu issue persists. Standalone 0.3.17 did not reproduce the restart. Preserve this comparison. The outer process need not have restarted. [Account report](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/performance/local-account-findings.md#6-loading-storage-shader-compilation-and-stability) · [control](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/PENDING.md).
