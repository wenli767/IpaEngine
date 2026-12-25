# Older processors: Armv8.0, without LSE and FP16

`ikernel` runs instructions of iOS that Armv8.0 processors do not have. iDroid does not support these
processors. The setup screen lets them through, and says that the missing instructions are done in software.

These are the Cortex-A53, A57, A72 and A73, so Snapdragon 680 and Kirin 710, 960 and 970, for example.
**Tested on one phone**, a Huawei nova 9 SE (Snapdragon 680, Android 11, Linux 4.19). The other
[requirements](../README.md#requirements), such as Linux 4.14, still apply. On processors that have the
instructions, none of this runs (checked on a Poco X3 NFC).

Counts are for iOS 27.2.1's shared cache:

| Set | What it does | Instructions |
| --- | --- | --- |
| LSE (Armv8.1) | atomic operations: `LDADD`, `SWP`, `CAS`, `CASP` | about 929,000 |
| FP16 (Armv8.2) | arithmetic on half-precision numbers | about 67,000 |
| DotProd (Armv8.2) | `SDOT`, `UDOT` | about 1,200 |
| RDM (Armv8.1) | `SQRDMLAH`, `SQRDMLSH` | about 180 |

## How it works

1. The instruction raises SIGILL, and `ikernel`'s handler gets it (`kernel/isa_compat.cpp`).
2. The handler writes a **stub** that does the same. The stub saves the registers it needs below the
   red zone and changes only the instruction's results.
   - LSE (`kernel/lse.cpp`): a load-exclusive/store-exclusive loop.
   - FP16 (`kernel/fp16.cpp`): widens the numbers to single or double precision, calculates there, and
     rounds once to half. RDM and DotProd are in the same file.
3. It rewrites the instruction to a branch into the stub. Later runs take no signal. A few, such as
   `FMOV W0, H0`, become one plain instruction and need no stub.

- **Where the stubs are** (`kernel/stubs.cpp`, `kernel/old_cpu_loader.inc`): 1.5 MiB in the gap after each part
  of the shared cache, after PACGA's; for programs and frameworks outside the cache, 64 KiB near them,
  made when needed.
- **Fork and exec:** a child inherits the stubs. They stay with the shared cache over an exec.
- **corecrypto** checks its own code, so its 3 atomic sites are not rewritten: they trap each time and
  continue in their stubs.

## Files

iDroid's files only call this code:

| File | What it has |
| --- | --- |
| `kernel/old_cpu.{h,cpp}` | whether the processor needs stubs, and what happens on a trap |
| `kernel/old_cpu_loader.inc` | the part that needs `loader.cpp`'s own variables, which includes it |
| `kernel/{lse,fp16,stubs}.{h,cpp}` | the stubs |
| iDroid's `kernel/loader.cpp` | 3 lines: two includes, and `reserve_stub_regions()` after `reserve_pacga_regions()` |
| iDroid's `kernel/isa_compat.cpp` | 7 lines: the include, the call in `emulate()`, and the resets after fork and exec |

## Differences from the processor

FP16 stubs differ from the processor in three ways: they do not set FP16's exception bits in FPSR,
they treat signalling NaNs as quiet ones, and a 64-bit fixed-point number of more than 53 digits may
be off in the last bit. `FRECPX` has no stub; iOS's shared cache does not use it.

## Tests

They run on the phone, without iOS, and are in `overlay/tests/host/`.

| Test | Part | What it checks |
| --- | --- | --- |
| `lsetest.cpp` | `forms` | 73,408 instructions: all kinds, sizes and orders, with registers that coincide. Results, memory, other registers, flags, stack pointer and red zone, against a model |
| | `traps` | real instructions: one trap for each site, then the branch |
| | `threads` | 2 processes of 8 threads on shared counters, locks and 128-bit values, and 3,000 sites that all meet at once |
| | `speed` | the cost of one instruction |
| `fp16test.cpp` | `forms` | 5,755 instructions of FP16, RDM and DotProd, against a model in exact arithmetic |
| | `traps` | a compiler's FP16 code: right results, one trap for each site |
| | `speed` | the cost of one instruction |

On a Huawei nova 9 SE (Snapdragon 680, Linux 4.19) all pass. Costs there:

| Instruction | Time |
| --- | --- |
| Atomic, in its stub | 13 ns (6 ns as a plain loop) |
| FP16, one number | 1 to 7 ns |
| FP16, 8 numbers: add, multiply | 8 ns |
| FP16, 8 numbers: multiply and add | 22 ns (1.3 ns for 4 single-precision numbers) |
| Any, when it traps | about 8,300 ns |

On a phone that has the instructions, `forms` also holds the processor itself against the model. This
has not been run yet.

## With iOS

On the same Huawei, iOS 27.2.1 starts, installs apps and opens them. Touch and the keyboard work.

**What it costs.** Share of the time of iOS's running threads spent in the stubs, from 1,100 to 2,400 samples
a run (24 December 2026):

| | Atomics, in the app | Atomics, all of iOS | FP16 |
| --- | --- | --- | --- |
| KMP App, scrolling (2 runs) | 0.5 and 0.8% | 1.4 and 1.5% | none seen |
| Wonderous, swiping (2 runs) | 0.5 and 1.4% | 1.0 and 1.6% | none seen |

| ExampleMVVM (UIKit) and CountriesSwiftUI | Time |
| --- | --- |
| First start of iOS with the first import, iOS over USB | about 4 minutes |
| Later start, engine off, to the app's first screen | about 10 seconds (2 runs) |
| First opening of an app while the engine runs | about 9 seconds |
| First opening of the keyboard | about 10 seconds |

No process rewrites more than about 2,000 instructions in a start.

Wonderous (Flutter) opens in under 5 seconds and draws correctly. In frames a second, on its Adreno 610:

| | Sharp (3x), 3 runs | Fast (2x) |
| --- | --- | --- |
| Swiping the home screen | 5, 5 and 5 | 23 |
| Scrolling an article | 9, 8 and 8 | 32 |

A Compose Multiplatform app (JetBrains' KMP App Template) works: pictures, scrolling at about 28
frames a second at Sharp, a details page and Back. From the engine off it is on screen in about 10 seconds.
Its very first opening took 63 seconds while iOS's missing files were fetched.

A web view opens (YouTube's page in Wonderous), about 15 to 30 seconds after the tap. Its video does not play yet: the
page goes blank as playback starts. Not tried yet: video outside a web view, and the camera.
