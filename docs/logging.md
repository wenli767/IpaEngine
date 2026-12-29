# Recording logs of an app

**Record logs** writes down what one iOS app asks of iOS and what it prints, while you repeat a problem.
Use it to report an app that shows a white screen, closes by itself, or has a button that does nothing.

## Record and share

1. On IpaEngine's home screen, tap **⋮** next to the app, then **Record logs**.
2. Tap **Record**. iOS restarts and the app opens.
3. Repeat the problem.
4. Go back to IpaEngine and tap **Stop and share**. iOS stops, and the logs go into a ZIP file.
5. Read the note about personal data, tap **Share**, and choose where to send it.

The home screen shows a card while an app is recorded. The recording stays on, also when iOS starts again,
until you tap **Stop and share** or **Discard**. Discard deletes what was recorded, and so does uninstalling the app.

For a report, open an [issue](https://github.com/Ma7moud3ly/IpaEngine/issues), say what you did and at what
time the problem came, and attach the ZIP.

**Settings > Share logs** makes the same ZIP at any time. Without a recording it has only the short log.

## Personal data

A recorded log can hold:

- names of files and folders the app uses
- what the app prints, which can include account names or addresses
- the first bytes of what it saves, sends, or exchanges with iOS

Nothing is sent by itself: the log stays on the phone until you share it. An attachment to a GitHub issue is
public.

## What is in the ZIP

| File | What it has |
|---|---|
| `device.txt` | The phone, Android, IpaEngine's version, the recorded app, and the sizes of the files |
| `ikernel.log` | What iOS's programs report; for the recorded app, every request |
| `ipa-board.log` | Opening the app: its start, first picture, retries, turning, iOS's questions |
| `store.log`, `store-fetch.log` | The parts of iOS that were downloaded, and errors |
| `gpu-host.log`, `gpu-probe.log` | Graphics |
| `logcat.txt` | IpaEngine's own Android messages |
| `crash/` | iOS's crash reports |
| `ikernel.previous.log` | The end of the log of iOS's start before this one |

Files that do not exist are left out.

## Reading `ikernel.log`

A number in brackets is the thread that made the request; `= errno` means that it failed.

| Line | Meaning |
|---|---|
| `writev fd 2: Something went wrong` | A message the app printed, on the error output (`fd 2`) or the standard output (`fd 1`). `NSLog`'s come as `writev`. Long messages are cut (`write` at 200 characters, `writev` at 600), a `write` of 1,024 or more is not shown, and letters outside English show as dots |
| `path /private/var/… -> …` | A file the app looked for, and where it is on the phone |
| `open … -> 23` | A file it opened |
| `[685] openat(…) = errno 0x2` | A request that failed. `0x2`: there is no such file; `0x3c`: a wait ended without an answer, which is often normal |
| `rcv id … size …` | A message from another program of iOS, with its first 96 bytes |

To see only the app's messages:

```sh
grep -aE "writev? fd [12]:" ikernel.log
```

## How it works

`RecordLog.java` keeps the app that is recorded. When iOS starts, `Kernel.java` adds options to `ikernel`:

| Option | What it does |
|---|---|
| `--log trap,path` | Logs each request to iOS with its result, and each file path |
| `--only APP,EXTENSION` | Only for the app's program and its extensions', by the names in their `Info.plist` |
| `--guest-env OS_ACTIVITY_DT_MODE=1` | Has iOS's `os_log` write to the standard error output, which the log has |

- **Names:** programs with the same name are recorded together. Most Flutter apps are called `Runner`.
- **Size:** the log keeps its first 16 MB and at least its last 32 MB. `ikernel` turns what is between into a hole
  in the file (`kernel/log.cpp`), so it takes about 55 MB at most. The ZIP has both parts and says what is missing.
- **Growth:** a Compose app on a Poco X3 NFC wrote about 1 MB while it opened, 15 KB a second at rest, and
  2 MB for eight scrolls.

## Performance logging in v0.3.5 experimental

Enable **Performance logging** in Settings, restart iOS, open the app, enter the scene and reproduce the lag. Use **Settings → Share logs** as usual. The recorder is off by default and independent of **Performance overlay**, **GPU deferred release** and the per-app **Record logs** tool. Turning the setting off removes performance entries from future exports immediately. A running recorder stops at the next iOS shutdown or restart. **Share logs** still includes the ordinary diagnostic logs and carries their privacy risks.

The recorder keeps one recorded boot in app-private storage and replaces it when the next recorded boot starts. This revision uses a fixed 32,776,192-byte file, below the 32 MiB budget. Startup, Android, guest, GPU, display, slow incidents, identity and interval summaries have separate capacities. Process, renderer, GPU client, queue and display peer identities use a bounded journal that reserves the earliest mappings. If it fills, the export reports how many new mappings were dropped. A surviving runtime can reattach to an active recording. The last recorded boot can still be shared after iOS stops. A capture from the first v0.3.5 build remains readable until the next recorded boot replaces it.

Use `python3 tools/performance/report.py share-logs.zip` to read the new entries. Add `--window START_SECONDS END_SECONDS` to compare periods from the same export. The report identifies matches, timed candidates and missing evidence.

### Record schema

`performance-current.jsonl` starts with a schema version, boot ID, monotonic origin, wall anchor and CPU tick rate. Each event is `[partition, sequence, event, begin_ns, end_ns, source, a, b, c]`. Source and aliases are scoped to one boot. A partition footer reports snapshot cutoff, overwrites, missing records and dropped writes. The slow partition repeats sampled operation IDs for matching. Clock anchors include Android elapsed realtime and wall time so suspend offsets can be detected. Linux `CLOCK_MONOTONIC`, Java `System.nanoTime()` and the validated host completion timestamps use nanoseconds.

| Events | Meaning |
|---|---|
| 1–11 | Runtime start, reattach, stop, failure, preparation, kernel launch, normalized cache outcome, GPU attempt, app-open, board-ready, boot options. |
| 20–31 | Clock anchor, resources, process/thread CPU ticks and faults, process coverage, touch phase, touch write start/end, software bitmap callback, store byte delta, RSS/faults, dropped pending touches. |
| 40–51 | Guest process/image lifecycle, sampled compatibility/fault spans, lazy-store request spans, kernel panel receipt, guest exit and categorized syscall wait spans. Compatibility sampling uses 1/1024 for ISA and fault handlers, and 1/256 for nested page rewriting. Selected syscall classes use 1/16. The recorder summarizes sampled durations by process and category and limits detailed sampled pairs to five per category per second for the selected executable and five for all other processes. Slow spans also use a reserved partition. These durations can overlap. |
| 60–74 | GPU host, peer-client and queue mappings, observed or host-published command submissions, completion observations with usable device times, capture gaps, wait spans, relay sends and client close. |
| 80–86 | Hardware frame receive, apply, skip/reject, available transaction feedback, layer hide and peer identity. A direct socket peer allows relay sends to be joined with Android receives by the frame packet sequence. |
| 87 | Completed interval summaries. Fields are category, measured event count and maximum observed duration or frame gap. Coalescing and missing intervals remain distinguishable from zero-duration measurements. |

The guest executable alias is assigned at actual guest exec using the installed bundle's executable for the selected app. If the capture starts without a known selected executable, or the user switches apps during a boot, treat the foreground mapping with that limitation. GPU joins require a confirmed host peer and queue generation. A host ring scan can observe a publication late, so the report only derives publication-to-start timing where the host directly observed the publish. Completion observation is separate from execution. Raw command addresses, process names, touch coordinates, payloads and paths are excluded from the performance entries. The store fallback combines timed guest requests and app-local fetched-byte counters. Root-only scheduler and driver counters, shader-helper internals, per-app payload network activity, and visible pixel-update cadence remain unavailable. Report Android transaction timing and delivered FPS as such.


## Turning logging off in v0.3.6 experimental

Turn **Settings → Logging** off, stop IpaEngine, then reopen the same app. This
disables Performance logging, per-app recording, keyboard tracing and Share logs,
and stops persistent kernel, GPU host, board and firmware-store diagnostic output
during play. Existing captures are kept. The default is on, preserving the
previous behavior and individual recording preferences. Turn Logging on and
restart to resume recording.

Driver readiness and firmware extraction checks can use temporary startup
output. IpaEngine discards that output after the check. Android can still generate
system diagnostics, and logcat filtering in IpaEngine's processes depends on
Android's process-level logging API.


## Comprehensive capture and Tiny Town markers in v0.3.7 experimental

Enable **Logging** and **Performance logging**, stop IpaEngine, and open Frenzy
again. Use the ordinary screens first. When the recorder attaches, a small
button appears inside the app panel. Tap **Mark opening** just before opening
Tiny Town. Tap **Mark playable** once you can move. Keep playing briefly and
use **Settings → Share logs**. Both timestamps and the continuous baseline share
the same monotonic clock, one boot, one 32 MiB recorder and one ordinary ZIP.
The markers report what the tester sees and do not inspect Frenzy's internal
state. A missing playable tap stays missing. Each additional pair has its own
attempt number.

The broad sampler uses existing bounded buffers and one background worker.
The event layout remains compatible with schema 2. An updated desktop reporter
reads v0.3.5/0.3.6 captures as well as these additional events:

| Events | Additional evidence |
|---|---|
| 12–13 | Opening/playable with attempt number, and device-counter availability snapshots or loss. |
| 32–34 | Owned-process main-thread ticks, state and last CPU; cumulative schedstat when available; process physical storage bytes. Schedstat may be disabled by the device even when its file exists. |
| 35–39 | Android UID traffic (shared across processes); GPU clock, KGSL busy/total window and mapped memory plus CPU policy clock where readable; CPU/memory/I/O pressure; sampler CPU cost and main-thread/I/O coverage. A denied or unsupported source is reported separately from a valid zero. |
| 52–53 | Sampled selected-app main-thread time in compatibility, fault and syscall categories, plus reserved slow main-thread samples. CPU time uses the thread clock and is separate from wall time. The broad trap sample excludes fast time traps and may overlap other categories. These samples do not give exclusive time for every guest or host function. |
| 74 | Submit-ring bytes waiting for consumption and completion-ring bytes waiting for host observation, at observed queue activity. Missing samples do not establish an idle queue. |

Regular input, GPU command, wait, frame, temperature, memory and lazy-store
measurements continue. Anonymous process and frame identities are kept through
the capture. The report separates the marked phases and retains availability
and loss information. Physically measured GPU busy time requires readable
driver counters. The build does not capture proprietary in-app call stacks,
Mach IPC destination identities, app payloads, visible pixel updates, or
device-wide kernel traces outside Android's app permissions. GPU command
duration and ring depth remain available when hardware counters are denied.

## GPU memory in v0.3.8 experimental

The Tiny Town markers and all existing performance data stay in the same
Share logs ZIP. The graphics host samples Vulkan heaps once per second while
recording. Mode 1 is live driver allocation accounting via
`VK_EXT_device_memory_report`. Mode 2 is the driver's per-process heap usage
estimate from `VK_EXT_memory_budget`. Mode 0 indicates that no supported
measurement was available. Mode 3 indicates a transient skipped sample. The
host reports allocation failures and invalidates the exact ledger after any
dropped or unrecognized event, falling back to the estimate when available.
The recorder does not log device memory objects or addresses.

The IOSurface allocator also reports how much of the shared pool is assigned
to surfaces, how much is awaiting release, and the session allocation high-water
mark. These bytes represent allocator occupancy. They do not establish physical
GPU residency, and may overlap the Vulkan measurement. Keep the two series
separate.

Performance event 88 contains per-heap Vulkan usage and budget, identified by
graphics host and sample timestamp. Events 89 and 90 contain surface pool
capacity, assigned and retiring bytes, live count, and high-water mark or
accounting inconsistency. Event 91 contains the Vulkan measurement mode and
allocation health counters. The current GPU-memory support on the Galaxy S20
must be confirmed from a fresh capture.

## v0.3.10 instruction diagnostics

The existing opt-in Performance logging switch also samples ISA compatibility
attempts from the selected guest executable and WebKit-class guest processes.
No new setting, root access, per-instruction trace, register contents, guest
data, payloads or file paths are collected. The existing 32 MiB recorder and
Share logs export remain unchanged in size.

- Event 92 (guest partition): original guest PC, 32-bit instruction word (bit
  32 marks the process leader), and in-handler thread CPU nanoseconds (-1
  unavailable). Begin/end are monotonic wall timestamps. Mean randomized
  sample stride approximately 4096 attempts per thread; initial 4096 and
  partial intervals can omit rare instructions. Sampling begins after the
  existing instruction read in isa_compat::emulate; attempts that fall back
  elsewhere are not included in the sampled timing. Signal delivery and
  return, before/after handler execution, are not included.
- Event 93 (summary partition): leader user ticks, system ticks and reserved
  zero from the already-read /proc stat, on the standard sampler cadence.
  Kernel ticks cover all kernel work, not just ISA signal handling.

The desktop reporter groups instruction encodings, process role and leader/
worker, retains unknown opcodes, ranks hot PCs, reports the sampled and estimated
in-handler CPU and compares leader CPU mode totals. Use its existing
`--window START END` option for the loading and movement intervals. The PC
can be symbolized offline against the matching firmware cache (upstream
`scripts/sym.sh`); address range alone does not identify JavaScriptCore or JIT
code. Export is private, as with earlier diagnostics; do not commit raw traces.
Sample rates and CPU cost extrapolations are estimates; inspect loss footers.
The extra sampling's S20 overhead is not measured yet.

Event 94 (guest partition): a positive A is the cumulative successful JIT authenticated branch/return replacement count (first and power-of-two milestones); B/C are original/replacement words. A=0, B=1, C=alias length records successful shared-alias enrollment. Absence is not proof that there were no JIT sites.


Event 95 (guest partition; v0.3.12): C low byte indicates lifecycle event: 1 origin added (A/B base/length), 2 shared candidate (A/B source/length, C bits 8–11 source protection, 12–15 alias protection), 3 post-protection readiness count (A count, B protection), 4 first selected ISA sample startup state (A requested, B effective), 6 sampled miss milestones (A PC, B cumulative sampled misses, C bits 8+ tracker state: 0 untracked, 1 origin, 2 candidate not ready, 3 ready), 7/8 failed origin/candidate enrollment, 9 actual host VMA covering a missed PC (A/B base/length, C bits 8–10 protection and bit 11 shared), 10 unavailable host VMA (A PC, B scanned bytes). Read-only VMA lookup is limited to the first seven power-of-two sampled misses per process, with a 1 MiB scan cap and no pathname collection. The device report also records the selected preference. Event 94 remains backward-compatible.

## v0.3.14 experimental capture

The same Performance logging switch, one-boot export and ring sizes apply. Export before another recorded boot. Timing is relative to the monotonic boot origin. No PCM is retained. The reporter lists the first 40 audio incidents per layer in the selected window. Narrow the window for later incidents. An absent source or missing interval gives no evidence of continuity.

| Event | Interpretation |
|---|---|
| 96 guest | Source is the bridge process. A is the subtype. B/C give (1) received packets/bytes, (2) discarded bytes/peak pending bytes, (3) EAGAIN count/suppressed events, (4) arrival gap ns/pending bytes, (5–6) discard bytes/pending due to overflow or missing client, (7) outstanding bytes at disconnect, (8) bytes blocked/count, (9) bytes sent including headers, (10) client connected. Totals reset with each speaker link. |
| 97 Android | Source is the track probe's monotonic creation time. A identifies (1) sample rate/channels × 100 + bits, (2) bytes read/written including priming writes, (3) trimmed bytes/suppressed events, (4) read interarrival ns/bytes, (5) observed underrun delta/estimated queued frames, (6) estimated queued frames/latency ms, (7) trim bytes/lag bytes, (8) stop read result/queued frames, (9) play target, (10) re-prime queued frames/target, (11) release, (12–13) write or socket read ns/result, (14) re-prime count/platform underrun counter, (15) buffer/capacity in frames, (16) track performance mode. Optional counters use −1 when unavailable. |
| 98 guest | Sampled entry to the opt-in FJCVTZS path. Same sampling decision as event 92. A/B are the instruction site and word. Do not count this as an extra conversion or a saved trap. |
| 99 guest | Existing sampled waits over 50 ms admitted to the incident reserve for selected, WebKit or board processes. A is the operation ID, B an opaque thread alias, C the category in bits 0–7, role in bits 8–15 and process leader flag in bit 16. No raw thread IDs. |

Audio summaries update approximately once a second during activity and at teardown. Each probe allows 20 detailed incidents between summaries. Gap and slow-call threshold is 20 ms. Idle, deliberate silence and blocking in the consumer can all produce arrival gaps. The platform counter is polled periodically and around low queue depth, so a delta is observed at poll time. Neither the guest driver write time nor exact acoustic output time is available. Check suppression totals, recorder loss, discontinuities and recording alignment before interpreting an event.

The report also shows the first and second complete 20-second windows after each playable marker, when covered by the capture. These windows use Android apply times and do not establish visual motion or cache state. Use the same actions for comparison. The wait section uses the twelve largest apply gaps over 100 ms in the selected window. A concurrent wait can be incidental, even on a process leader.

### v0.3.15 root-cause probes (additive schema 2)

All probes require the existing boot-scoped Performance logging switch. Existing events and
ring layout remain unchanged. New numeric IDs do not include raw message or audio data.
No performance policy changes are intended. Records retain their original observation
boundaries; a timestamp coinciding with frame delivery is not a causal dependency.

| ID / partition | Source | A / B / C |
| --- | --- | --- |
| 100 guest | Speaker generation | Process / image / attachment=1 |
| 101 guest | Speaker generation | Attempted PCM bytes / accepted PCM bytes / calls (cumulative, header excluded) |
| 102 guest | Speaker generation | Error count / short writes / unknown accounting |
| 103 guest | Speaker generation | Attempt bytes / accepted bytes / error class (0 success, 1 would block, 2 interrupted, 3 other) |
| 106 guest | Speaker generation | Received bytes / current pending bytes / 1 attach, 2 periodic, 3 close |
| 104–105 guest | Guest process | Parent trap ID / image or operation kind / kind or result class. Kind=1 send, 2 receive, 3 combined; outcome=0 success, 1 timeout, 2 interrupted, 3 other. |
| 107 guest | Guest process | Unique sampled queued message token / parent trap ID (0 unknown) / 1 enqueue, 2 dequeue, 3 discard |
| 108 identity | Guest process | Image / WebKit subtype (1 content, 2 GPU, 3 networking, 0 unknown) / 0 |
| 109 Android | Helper process | Threads enumerated / sampled / scan unavailable |
| 110 Android | Track generation | 1 raw playback-head position and rate; 2 timestamp frame position and monotonic timestamp |
| 111 identity | Guest process | Wait-thread alias / sampler thread alias / image |
| 112 guest | Speaker generation | Process / writer thread alias / image |
| 113 guest | Guest process | Parent trap / thread alias / image |
| 114 guest | Guest process | Parent trap / child phase kind / outcome class |
| 115–116 Android | Sampler thread | 115 user/system ticks and state; 116 schedstat CPU/runnable ns and slices |
| 117 guest | Speaker generation | Suppressed detail / format status (1 accounted, 2 unknown) / last writer alias |
| 125 Android | Identity-checked active PCM writer alias | Effective signed Linux nice (two's complement) / Linux scheduler policy / 0; obtained from the already-read /proc task stat (fields 19 and 41), no extra file read |
| 126 guest | Speaker generation | Active writer alias / packed requested guest QoS state / bounded repair result (0 no boost requested, 1 already sufficient, 2 repaired, 3 permission denied, 4 unavailable or busy, 5 other rejection) |
| 127 guest | Guest process | Fixed shared-cache FJCVTZS source PC / original instruction word / cumulative *successfully published* native-thunk count (powers of two only) |

**v0.4.1 audio policy correction:** Active even when Performance logging is
**off**. Only the audio-opened PCM endpoint, after its successful 16-byte format
header and an actual PCM write, may trigger the repair; endpoint duplication,
close, guest exec, reused descriptors and process-fork identity fail closed.
At most once per 10 seconds on an enrolled PCM writer, compare effective Linux
nice with its *already requested*, capped guest QoS. If it was demoted and
permissions allow, restore only that policy. Never boost above the guest
request or demote an already higher-priority thread; stop retrying after
EPERM/EACCES on the same writer. Events 125–126 are optional readback, **not
prerequisites** for the correction. Missing policy, /proc coverage or actual
PCM delivery leaves audio causation unresolved; no audible success is claimed.

Guest exec roles 7 (MTLCompilerService), 8 (AudioConverterHighCapacityService), and 9
(audiomxd) supplement existing role values. Android truncated comm is a sampling hint,
not proof of the guest executable. Track event 97 subtype 17 records rate adjustment request/result.

The recorder uses 131,072 guest slots and 16,384 protected identity slots. New global detail
quotas are 8/s for writer anomalies and alias changes, 20/s parent IPC operations (begin/end,
thread and up to two phases), and 16/s sampled message enqueue plus matching dequeue/discard.
Speaker counters emit three records each active second per tracked endpoint (8 local slots),
plus a bridge summary per second. Worker sampling adds four helper groups of up to eight
threads per four seconds. For a 195-second capture, the IPC quotas alone can add at most
approximately 26,000 guest rows, before speaker and existing producers. Retention is not
guaranteed; inspect actual partition loss. No new ring allocation, blocking lock, raw PCM,
guest messages or path export; the optional helper thread enrollment reads proc stat at startup.

The current implementation uses a bounded descriptor generation/epoch map and conservatively
leaves untracked inherited/transferred descriptors unknown. The message side table is bounded
to 64 slots, collisions drop matching evidence. Trap phases distinguish send/receive options;
a combined call is not proof of a reply. Events 118–121 add connection enrollment/close/format: 118 guest source=connection,
A=speaker, B=server process, C=client process; 119 guest source=connection, A=sent bytes
including header, B=pending bytes, C=speaker; 120 Android source=track, A=server,
B=client, C=rate<<32 | frame bytes; 121 guest source=speaker, A=rate, B=channels,
C=bits. The reporter admits only unique fully retained peer lifecycles with a matching
format; reconnects or incomplete peer identity remain unknown. Producer supply before the prebuilt guest HAL write remains
opaque. Existing relay/frame joins remain separate from these IPC observations. Report missing
and incomplete evidence as unresolved; do not use these observations as proof of a fix.
