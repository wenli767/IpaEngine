# CPU execution, JIT and PAuth

[Routes](INDEX.md) · [Build identity](compatibility.md#build-identity) · S20, December 28–31, 2026

**Finding.** The custom WebKit JIT fix activated on several experimental builds. Its coverage of hot code during standalone gameplay remains unknown. Separate enabling the feature, finding a valid executable/writable pair, patching eligible instructions and improving performance.

## PAuth and maximum protection

| Experimental build | Test and evidence |
| --- | --- |
| 0.3.9 `ec9a910` | Sparse JIT allocation backport. Owner felt no improvement. Reverted for 0.3.10. |
| 0.3.10 `61ab8b7` | WebKit main thread sampled 11,888 address-PAuth attempts including 5,807 RETAB, vs 411 FJCVTZS. At 1 in 4,096 sampling, about 48.7 million PAuth attempts. Kernel consumed ~62 of 83.4 CPU seconds. |
| 0.3.11 `6bb878f` | Owner confirmed selecting the switch, the export lacked an effective-state field. No successful alias enrollment or branch patches in two runs. Estimated 425–465k PAuth attempts/s. The account summary reported 18.3–28.9 delivered FPS vs 45.5 on 0.3.10 in unmatched runs. |
| 0.3.12 `f0cbc78` | Guard-page replacement and delayed protection tracking exposed the origin and shared candidate. State 2, zero patches, ~471k attempts/s. Successful maximum-protection replies did not give the two views their required rights. |
| 0.3.13 `29319ec` | Checked actual RX/RW rights and per-view ceilings before patching through a verified shared alias. RX/RW narrowing at 23.123/23.170 s, first patch at 23.981 s, ≥32,768 by 59.926 s. Removed expensive missed-PC map scans. |
| 0.3.14 `e7d2f9b`, 0.3.17 `a760a8b` and 0.4.0 `7ea23b1` | Each capture reached ≥32,768 patches. The 0.13 migration carried the fork correction. Preserve it when evaluating upstream runtimes. |

**Interpretation.** Estimated PAuth rate fell to ~7.6k/s in 0.3.13 (98.4% lower). Kernel CPU fell from ~0.56 to ~0.12 s per elapsed second. Delivered FPS in the first 20 s rose from 36.1 to 47.95. Owner felt smoother gameplay. Interaction differed and diagnostic scans changed. The 98.4% figure applies only to sampled trap rate. Stalls persisted.

Evidence — [experimental captures](https://github.com/wenli767/IpaEngine/blob/7659f7814ccd7861984f4ae0b324bfae3aa395b0/PENDING.md), [0.3.14 follow-up](https://github.com/wenli767/IpaEngine/blob/b0f70ae1e260917e0096fc81a7cf072a5be4b53c/PENDING.md), [VM discrepancy, alias safety, tests and measurements](../jit-upstream-findings.md), [upstream issue draft](../jit-upstream-issue.md). The draft concerns maximum-protection semantics. It does not establish upstream integration.

## Standalone 0.3.17 · 2930386

December 30 21:11 and 21:30, short boot and keyboard captures, Sharp 3×. Event 95 code 4 had requested=1 and enabled=1. Busiest generic guest aliases 140 and 139 showed eligibility misses at powers of two through 64. State 0 means the PC had neither a tracked JIT origin nor an executable alias. No positive patch event 94 retained. Guest partition overwrites 0 in each, drops 2 and 0.

These captures do not cover matched Tiny You gameplay. Standalone and experimental native assets matched. Compare workload, process role, address range registration and event lifetime before proposing a regression. A missing positive event here cannot overturn verified experimental activation. [Original event interpretation](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/docs/s20-adb-performance-experiments.md#jit-pauth-reanalysis-december-31) · [guest CPU samples](scheduling-ipc.md#guest-and-host-cpu).

## Fallback misses outside tracked JIT regions

The [second account](https://github.com/wenli767/IpaEngine/blob/66d4b29ba9c3776beef4e2d71cd8e8304e9ac9a4/docs/performance/IPAEngine_Chat_Discoveries_2026-12-31.md#6-jit-pauth-javascript-and-mach-code-paths) reports millions of failed fallback lookups outside recognized JIT regions. The summary gives no exact build, duration, denominator or measured CPU cost. The standalone sample above reaches a reported threshold of 64. Do not assign the millions figure to that sample, extrapolate it from sparse markers, or subtract misses from verified patch counts. Successful patching and unrelated misses can coexist. Any proposed optimization needs the same process and range identity, lookup frequency and time spent on a representative workload. Preserve the verified protection checks.

## Fast number conversion · FJCVTZS / JSCVT

This is a separate instruction path. The 0.3.13 sample retained 458 FJCVTZS leader events. The 0.3.14 shortcut still traps and dispatches to software earlier, with 458 sampled fast-path entries in its own run. Experimental 0.3.17 had fast conversion on, standalone short captures had it off. In 0.4.0, 80 samples during a 1.276 s pause extrapolate to ~328k attempts. The timing alone cannot identify the cause. Integrated 0.4.1 `d713ffb` included a native fixed-site correction. Its export exists, but no isolated gameplay gain was established. The 0.3.18 parser originally rejected seven valid event 127 JSCVT milestone records. Distinguish them from PAuth patch event 94.

Sources — [migration analysis](https://github.com/wenli767/IpaEngine/blob/f17647d7b2e128b13b5a5fe1609dbe52030ec695/PENDING.md), [integrated implementation](https://github.com/wenli767/IpaEngine/blob/16d6328be967ab7cb67b8827aa69d5a3ea847295/PENDING.md), [v0.3.18 and v0.4.1 forensics](https://github.com/wenli767/IpaEngine/blob/166e25cba5af4b45f50a5f37319d9276b3ab4ede/docs/v0.3.19-existing-capture-forensics.md). For libobjc guard coverage, zero instructions and SIGILL see [loading](loading.md#webkit-crashes).
