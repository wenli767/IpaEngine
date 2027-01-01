#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize bounded IpaEngine recorder entries from the ordinary Share logs ZIP."""

import argparse
from bisect import bisect_left
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import zipfile

DEVICE_COUNTERS = {1: "GPU clock", 2: "GPU busy window", 3: "GPU mapped memory",
                   4: "CPU policy clock", 5: "system pressure", 6: "Android UID network"}
MAIN_CPU_CLASSES = {1: "ISA compatibility", 2: "guest fault", 3: "page rewriting",
                    18: "firmware store", 20: "all sampled non-fast traps"}

MS = 1_000_000
SECONDS = 1_000_000_000
MAX_ENTRY = 112 * 1024 * 1024
MAX_RECORDS = 512000
ROLES = {1: "selected guest executable", 2: "guest", 5: "WebKit", 6: "compositor or board", 7: "MTLCompilerService",
         8: "AudioConverterHighCapacityService", 9: "audio mixer"}
GUEST_WAITS = {1: "Mach IPC", 2: "Mach semaphore", 3: "event/poll", 4: "thread synchronization",
               5: "file open/read", 6: "network syscall", 7: "read (file or socket)"}
HOST_WAITS = {1: "GPU block release", 2: "pipeline create request", 3: "surface writer wait",
              4: "surface block release", 5: "display swap", 6: "display buffer wait"}
FAILURE = "The first recurring delay remains unresolved."


# Match PerformanceCapture.validEvent for schema 3. Earlier schemas retain their
# original bounds for backwards compatibility with archived Share logs.
def valid_event(schema, partition, event):
    if schema != 3:
        return 1 <= event <= {1: 99, 2: 121}[schema]
    if partition == 0:
        return 1 <= event <= 13
    if partition == 1:
        return 20 <= event <= 31 or event in (97, 109, 110, 115, 116, 120, 122, 125)
    if partition == 2:
        return (40 <= event <= 53 or 100 <= event <= 107 or 112 <= event <= 114
                or event in (92, 94, 95, 96, 98, 99, 117, 118, 119, 121, 123, 124, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139))
    if partition == 3:
        return 60 <= event <= 77
    if partition == 4:
        return 80 <= event <= 86
    if partition == 5:
        return event in (27, 42, 44, 46, 51, 53, 64, 68)
    if partition == 6:
        return event in (40, 41, 49, 60, 61, 62, 70, 85, 108, 111)
    if partition == 7:
        return 32 <= event <= 39 or 87 <= event <= 91 or event == 93
    return False


def read_session(stream):
    header = json.loads(stream.readline(8192))
    schema = header.get("schema")
    if schema not in (1, 2, 3) or header.get("clock") != "monotonic_ns":
        raise ValueError("unsupported performance schema or clock")
    partitions = 6 if schema == 1 else 8
    records, coverage, invalid = [], {}, 0
    seen = set()
    for raw in stream:
        if len(raw) > 512:
            raise ValueError("performance record exceeds the schema bound")
        try:
            row = json.loads(raw)
            if isinstance(row, dict) and 0 <= row["partition"] < partitions:
                coverage[row["partition"]] = row
                continue
            if not isinstance(row, list) or len(row) != 9 or any(type(v) is not int for v in row):
                raise ValueError("invalid record")
            partition, seq, event, start, end, *_ = row
            if partition not in range(partitions) or seq < 1 or not 0 < start <= end or not valid_event(schema, partition, event):
                raise ValueError("invalid record bounds")
            if (partition, seq) in seen:
                raise ValueError("duplicate partition sequence")
            seen.add((partition, seq))
            records.append(row)
            if len(records) > MAX_RECORDS:
                raise OverflowError("too many performance records")
        except (KeyError, TypeError, ValueError):
            invalid += 1
    return header, sorted(records, key=lambda r: (r[4], r[3], r[0], r[1])), coverage, invalid


def gaps(records, event):
    groups = defaultdict(list)
    for _, _, kind, _, end, source, *_ in records:
        if kind == event:
            groups[source].append(end)
    return {source: [(b - a) / MS for a, b in zip(times, times[1:])]
            for source, times in groups.items()}


def percentile(values, fraction):
    return sorted(values)[max(0, math.ceil(len(values) * fraction) - 1)] if values else None


def duration_text(values):
    if not values:
        return "unavailable"
    return f"p95 {percentile(values, .95):.2f} ms, max {max(values):.2f} ms (n={len(values)})"


def select_renderers(records):
    # Admit a GPU client only when /proc start identity was captured both at guest exec and
    # at SO_PEERCRED enrollment. An exec after enrollment makes that client's role ambiguous.
    images = defaultdict(list)
    for _, _, event, start, _, source, image, role, _ in records:
        if event == 41 and source:
            images[source].append((start, image, role))
    clients = {}
    queue_clients = {}
    for _, _, event, when, _, source, a, b, _ in records:
        if event == 61 and b in images:
            generations = images[b]
            if generations and generations[-1][0] <= when:
                clients[source] = (b, generations[-1][2])
        elif event == 62:
            queue_clients[source] = a
    return {queue: clients.get(client, (0, 0)) for queue, client in queue_clients.items()}


def display_matches(by_event, all_records):
    """Match direct peers by identity, and relay peers by a sustained packet sequence."""
    host_processes = {r[6]: r[5] for r in all_records if r[2] == 60 and r[6]}
    peers = {r[5]: r[7] for r in all_records if r[2] == 85 and r[7]}
    sent = defaultdict(list)
    for row in by_event[69]:
        if row[7] == 1:
            sent[row[6]].append(row)

    direct, inferred = defaultdict(list), defaultdict(list)
    for received in by_event[80]:
        generation, sequence = received[5:7]
        peer = peers.get(generation)
        if not peer:
            continue
        host = host_processes.get(peer)
        if host is not None:
            matches = [row for row in sent[sequence] if row[5] == host]
            if len(matches) == 1:
                direct[generation].append((matches[0], received))
        elif len(sent[sequence]) == 1:
            sender = sent[sequence][0]
            # The observer can be scheduled after the receiver. Bound inference
            # to near-simultaneous events without assuming their observed order.
            if abs(sender[4] - received[3]) <= 10 * MS:
                inferred[generation].append((sender, received))

    direct_keys = {(sender[5], sender[6]) for matches in direct.values() for sender, _ in matches}
    claimed = Counter((sender[5], sender[6]) for matches in inferred.values() for sender, _ in matches)
    linked = {}
    for generation, matches in inferred.items():
        if len(matches) < 3 or len({sender[5] for sender, _ in matches}) != 1:
            continue
        keys = [(sender[5], sender[6]) for sender, _ in matches]
        if any(key in direct_keys or claimed[key] != 1 for key in keys):
            continue
        if any(b[0][6] <= a[0][6] or b[0][4] < a[0][4] for a, b in zip(matches, matches[1:])):
            continue
        if not any(a[0][6] + 1 == b[0][6] == c[0][6] - 1 for a, b, c in zip(matches, matches[1:], matches[2:])):
            continue
        linked[generation] = matches
    return direct, linked


def describe_display_matches(by_event, direct, relayed):
    applied = {(row[5], row[6]): row for row in by_event[81]}
    out = []
    for matches, label, evidence in (
        (direct, "Direct relay joins", "peer identity and frame packet sequence"),
        (relayed, "Inferred relay joins", "unique frame packet sequences and matching timestamps"),
    ):
        if not matches:
            continue
        received = [row for group in matches.values() for _, row in group]
        durations = [(applied[(row[5], row[6])][3] - row[3]) / MS for row in received
                     if (row[5], row[6]) in applied and applied[(row[5], row[6])][3] >= row[3]]
        out.append(f"{label}: {len(received)} received and {len(durations)} applied, using {evidence}.")
        if durations:
            out.append(f"Matched Android receive-to-apply: {duration_text(durations)}.")
            if max(durations) >= 50:
                out.append(f"A matched frame took {max(durations):.1f} ms from Android receive to apply.")
    return out


def candidates(by_event, renderers, coverage, origin, frame_matches):
    result = []
    frame_gaps = sorted((a[0][4], b[0][4]) for group in frame_matches
                        for a, b in zip(group, group[1:])
                        if b[0][6] == a[0][6] + 1 and b[0][4] - a[0][4] >= 50 * MS)
    gap_starts = [start for start, _ in frame_gaps]

    def aligns_with_display(span):
        length, left, right = span
        if length < 50 * MS:
            return False
        tolerance = min(50 * MS, length // 5)
        i = bisect_left(gap_starts, left[3] - tolerance)
        while i < len(frame_gaps) and frame_gaps[i][0] <= left[3] + tolerance:
            if abs(frame_gaps[i][1] - right[3]) <= tolerance:
                return True
            i += 1
        return False
    slots_lost = any(coverage.get(3, {}).get(key, 0) for key in ("missing", "dropped"))
    for queue, (owner, role) in renderers.items():
        if role not in (1, 6):
            continue
        submissions = sorted((r for r in by_event[63] + by_event[71] if r[5] == queue), key=lambda r: r[3])
        completions = [r for r in by_event[64] if r[5] == queue]
        joined = {r[6] for r in completions}
        spans = [(b[3] - a[3], a, b) for a, b in zip(submissions, submissions[1:])]
        if role == 6:
            spans = [span for span in spans if aligns_with_display(span)]
        if len(submissions) >= 5 and spans and not slots_lost and not any(r[5] == queue for r in by_event[66]):
            length, first, second = max(spans, key=lambda pair: pair[0])
            before = [r for r in submissions if r[3] <= first[3]]
            in_gap = [r for r in completions if first[3] < r[4] < second[3]]
            pending_then = {r[6] for r in before} - {
                r[6] for r in completions if r[4] < second[3]}
            if length >= 50 * MS and len(before) >= 2 and not pending_then and joined and in_gap:
                at = (first[3] - origin) / SECONDS
                match = " A matched display frame gap occurred at the same time." if role == 6 else ""
                result.append(f"Queue {queue} ({ROLES[role]} #{owner}) had a {length/MS:.1f} ms gap at {at:.2f} s. "
                              f"Observed earlier submissions had completed by the next submission.{match}")
        submitted = {r[6] for r in submissions}
        execution = [(r[8] - r[7], r) for r in completions if r[6] in submitted and 0 < r[7] <= r[8] <= r[4]]
        if execution:
            elapsed, record = max(execution, key=lambda pair: pair[0])
            if elapsed >= 50 * MS:
                at = (record[7] - origin) / SECONDS
                result.append(f"Queue {queue} had a {elapsed/MS:.1f} ms command execution interval at {at:.2f} s. "
                              "Check workload or device contention in that interval.")
    return result


def capture_phases(records):
    markers = defaultdict(dict)
    ambiguous = set()
    ready = [r[3] for r in records if r[2] == 10]
    for row in records:
        if row[2] == 12 and row[6] in (1, 2):
            if row[6] in markers[row[7]]:
                ambiguous.add(row[7])
            markers[row[7]].setdefault(row[6], row[3])
    for attempt, stages in sorted(markers.items()):
        if attempt in ambiguous or 1 not in stages or (2 in stages and stages[2] <= stages[1]):
            yield attempt, None, None, None, None
            continue
        start = stages[1]
        end = stages.get(2)
        next_open = min((m[1] for m in markers.values() if m.get(1, 0) > start),
                        default=records[-1][4])
        baseline = max((r for r in ready if r < start), default=None) if attempt == 1 else None
        yield attempt, baseline, start, end if end is not None and end <= next_open else None, next_open


def wait_overlaps(by_event, origin):
    # Group by display generation. Emit only the largest gaps, in time order
    # within each attempt when called with --window. Overlap is not causation.
    applied = defaultdict(list)
    for r in by_event[81]:
        applied[r[5]].append(r[3])
    gaps = sorted(((b-a, a, b) for series in applied.values()
                   for a, b in zip(series, series[1:]) if b-a > 100*MS), reverse=True)[:12]
    if not by_event[99]:
        return ["Slow wait thread attribution unavailable."] if gaps else []
    out = []
    for duration, a, b in sorted(gaps, key=lambda x: x[1]):
        matches = []
        for row in by_event[99]:
            overlap = min(b, row[4]) - max(a, row[3])
            if overlap <= 0:
                continue
            owner, _, thread, flags = row[5:]
            role = ROLES.get((flags >> 8) & 255, "unknown")
            category = GUEST_WAITS.get(flags & 255, "other")
            label = "leader" if flags & 65536 else "worker"
            matches.append((overlap, f"{role} #{owner} {label} #{thread} {category} {overlap/MS:.1f} ms"))
        detail = ", ".join(value for _, value in sorted(matches, reverse=True)[:4])
        out.append(f"Apply gap {duration/MS:.1f} ms at {(a-origin)/SECONDS:.3f}s, "
                   f"sampled wait overlap only: {detail or 'none retained'}.")
    return out


WRITER_STATUS = {
    0: "success", 1: "target unavailable", 2: "missing keys", 3: "legacy identity/read failure",
    4: "schedstat unavailable", 5: "stale producer", 6: "process start mismatch",
    7: "thread start mismatch", 8: "process changed", 9: "thread changed",
    10: "target recheck unavailable", 11: "writer changed", 12: "initial process stat",
    13: "initial thread stat", 14: "invalid schedstat", 15: "final thread stat",
    16: "final process stat", 17: "sample emission",
}


def writer_intervals(by):
    """Use adjacent target polls only. Event 116 is also used for unrelated tasks."""
    rows = {r[1]: r for r in by[116] if r[0] == 1}
    total = run = wait = count = 0
    previous = None
    for poll in sorted((r for r in by[122] if r[0] == 1), key=lambda r: r[1]):
        row = rows.get(poll[1] - 1)
        key = tuple(poll[5:8])
        if poll[8] or not all(key) or not row or row[5] != poll[7] or row[3] > poll[3]:
            previous = None
            continue
        if previous and previous[0] == key:
            before = previous[1]
            delta = row[3] - before[3]
            # Sampling sleeps one second. Exclude long pauses and reset counters.
            if (0 < delta <= 1500 * MS and all(row[i] >= before[i] for i in (6, 7, 8))
                    and row[6] - before[6] <= delta and row[7] - before[7] <= delta):
                count += 1
                total += delta
                run += row[6] - before[6]
                wait += row[7] - before[7]
        previous = key, row
    return count, total, run, wait


def cadence_evidence(by, origin):
    """Same-boot observations only. Android applies cannot identify unique scene frames."""
    lines = []
    polls = Counter(r[8] for r in by[122])
    if polls:
        lines.append("Writer polls by status: " + ", ".join(
            f"{code} {WRITER_STATUS.get(code, 'unknown')}={count}" for code, count in sorted(polls.items())))
    if polls:
        count, total, run, wait = writer_intervals(by)
        if count:
            lines.append(f"Adjacent writer intervals {count} covering {total/SECONDS:.3f}s, "
                         f"running {run/SECONDS:.3f}s, runnable waiting {wait/SECONDS:.3f}s. "
                         "Partial coverage only. Wait time does not establish a missed audio deadline.")
        else:
            lines.append("No adjacent validated writer intervals. Scheduling delay is unknown.")
    applies = defaultdict(list)
    for r in by[81]:
        applies[r[5]].append(r[3])
    if not applies:
        return lines
    lines.append("Android apply timestamps cannot identify physical scanout, repeated content or unique guest frames.")
    intervals = []
    for generation, times in applies.items():
        times.sort()
        intervals.extend((b - a, a, b, generation) for a, b in zip(times, times[1:]) if b - a > 100 * MS)
    # The counter is observed at poll time. A positive delta cannot date the audible interruption.
    for duration, a, b, generation in sorted(intervals, reverse=True)[:12]:
        submits = sum(a < r[3] <= b for kind in (63, 71) for r in by[kind])
        completed = sum(a < r[4] <= b for r in by[64])
        relay = sum(a < r[3] <= b and r[7] == 1 for r in by[69])
        receipts = sum(a < r[3] <= b and r[5] == generation for r in by[80])
        changes = sum(r[7] for r in by[97] if r[6] == 5 and a < r[3] <= b)
        polls = sum(a < r[3] <= b and r[6] == 14 for r in by[97])
        lines.append(f"Apply gap #{generation} {(a-origin)/SECONDS:.3f}–{(b-origin)/SECONDS:.3f}s "
                     f"({duration/MS:.1f} ms), all queues submit/completion observations {submits}/{completed}, "
                     f"host sends {relay}, matching generation receipts {receipts}, "
                     f"audio counter samples {polls}, observed underrun delta events total {changes}.")
    if intervals:
        lines.append("Counts reflect retained events. Audio observations can lag interruption onset. "
                     "Zero observations cannot establish uninterrupted playback or a common cause.")
    return lines


def audio_findings(by_event, origin):
    labels = {
        96: {1: "packets/bytes", 2: "discarded bytes/peak pending", 3: "EAGAIN/suppressed",
             4: "arrival gap ns/pending", 5: "overflow bytes/pending", 6: "no client bytes/pending",
             7: "disconnect pending bytes", 8: "blocked bytes/count", 9: "sent incl headers", 10: "connect"},
        97: {1: "Hz/channels*100+bits", 2: "read/written incl padding", 3: "trim bytes/suppressed",
             4: "read gap ns/bytes", 5: "underrun delta/ahead frames", 6: "ahead frames/latency ms",
             7: "trim bytes/lag bytes", 8: "stop/read result and queued frames", 9: "play target frames",
             10: "reprime ahead/target", 11: "release", 12: "write ns/result",
             13: "socket read ns/result", 16: "track performance mode",
             14: "reprimes/underrun counter (-1 unknown)", 15: "buffer/capacity frames", 17: "requested playback rate/result"}}
    out = []
    for event, name in ((96, "bridge"), (97, "Android")):
        rows = by_event[event]
        if not rows:
            out.append(f"Audio {name}: no retained evidence.")
            continue
        latest = {}
        incidents = []
        for r in rows:
            source, kind, a, b = r[5:]
            label = labels[event].get(kind, str(kind))
            text = f"{(r[3]-origin)/SECONDS:.3f}s #{source} {label}={a}/{b}"
            if kind in (1, 2, 3, 14, 15, 16) or (event == 96 and kind == 9):
                latest[source, kind] = text
            elif event != 97 or kind != 6:
                incidents.append(text)
        out.append(f"Audio {name}: last retained counters per source (cumulative, may predate window end).")
        out.extend(latest.values())
        out.append(f"Audio {name}: {len(incidents)} retained events, showing first 40. Gaps include idle time.")
        out.extend(incidents[:40])
    return out


def diagnostic_findings(by_event, coverage, invalid, origin):
    """Do not infer causal edges from temporal proximity or incomplete sources."""
    out = []
    loss = invalid or len(coverage) != 8 or any(
        any(v.get(k, 0) for k in ("missing", "dropped", "overwritten"))
        for p, v in coverage.items() if p in (1, 2, 6))
    out.append("Root-cause probes: " + ("retained loss or missing coverage; conclusions limited."
                                        if loss else "no reported loss in probe partitions."))
    starts = defaultdict(list)
    for r in by_event[100]:
        starts[r[5]].append(r)
    for eid, rows in starts.items():
        totals = [r for r in by_event[101] if r[5] == eid]
        quality = [r for r in by_event[102] if r[5] == eid]
        bridge = [r for r in by_event[106] if r[5] == eid and r[8] in (2, 3)]
        if len(rows) != 1 or not totals or not quality or not bridge:
            out.append(f"Speaker #{eid}: missing or ambiguous endpoint evidence; unresolved.")
            continue
        latest = totals[-1]
        status = next((r for r in reversed(by_event[117]) if r[5] == eid and r[4] == latest[4]), None)
        if not status or status[7] != 1:
            out.append(f"Speaker #{eid}: format/coverage status unavailable; unresolved.")
            continue
        q = next((r for r in reversed(quality) if r[4] == latest[4]), None)
        if not q or q[8] or loss or latest[7] > latest[6]:
            out.append(f"Speaker #{eid}: incomplete writer accounting; unresolved.")
            continue
        attempted, accepted, calls = latest[6:]
        out.append(f"Speaker #{eid}: attempted {attempted}, accepted {accepted} bytes "
                   f"({calls} calls), errors={q[6]}, short={q[7]}. "
                   f"Bridge received {bridge[-1][6]} bytes at its own observation boundary; "
                   f"{status[6]} suppressed anomaly records.")
        if attempted > accepted and (q[6] or q[7]):
            out.append(f"Speaker #{eid}: rejected/short guest writes observed; "
                       "narrowed to writer boundary, audible causation unresolved.")
        else:
            out.append(f"Speaker #{eid}: no rejected bytes in retained writer totals; "
                       "production cadence, in-flight bytes and playback dependency unresolved.")
    if not starts:
        out.append("Speaker writer: no retained probe attachment; unresolved (older export or inactive source).")
    frame_times = defaultdict(list)
    for r in by_event[81]:
        frame_times[r[5]].append(r[3])
    stalls = sorted(((b-a, a, b) for times in frame_times.values()
                     for a, b in zip(times, times[1:]) if b-a > 100*MS), reverse=True)[:12]
    for duration, a, b in sorted(stalls, key=lambda x: x[1]):
        overlapping = [r for r in by_event[114] if r[3] < b and r[4] > a]
        out.append(f"Stall {(a-origin)/SECONDS:.3f}s, {duration/MS:.1f} ms: "
                   f"{len(overlapping)} sampled IPC phases overlap; "
                   "frame-producing dependency/release not established.")
    # A one-to-one peer lifecycle only when both sides enrolled and all relevant
    # records are retained. Never match reconnects solely by timestamp order.
    server = defaultdict(list)
    client = defaultdict(list)
    for r in by_event[118]:
        if r[7] and r[8]:
            server[(r[7], r[8])].append(r)
    for r in by_event[120]:
        if r[6] and r[7]:
            client[(r[6], r[7])].append(r)
    joins = 0
    for peers, links in server.items():
        tracks = client[peers]
        if loss or len(links) != 1 or len(tracks) != 1:
            continue
        link, track = links[0], tracks[0]
        close = [r for r in by_event[119] if r[5] == link[5] and r[8] == link[6]]
        if len(close) != 1 or not link[3] <= track[3] <= close[0][3]:
            continue
        format_rows = [r for r in by_event[121] if r[5] == link[6]]
        if len(format_rows) != 1:
            continue
        rate, channels, bits = format_rows[0][6:]
        if track[8] != ((rate << 32) | (channels * (bits // 8))):
            continue
        joins += 1
        out.append(f"Audio unique peer lifecycle: speaker #{link[6]}, connection #{link[5]}, "
                   f"track #{track[5]}, {rate} Hz, {channels * (bits // 8)} bytes/frame. "
                   "Connection send bytes include the format header; actual consumption still needs interval accounting.")
    out.append(f"Playback clock: {len(by_event[110])} retained observations; "
               f"{joins} unique complete peer lifecycles; other connection joins unknown.")
    helpers = [r for r in by_event[41] if r[7] in (7, 8, 9)]
    if helpers:
        for r in helpers:
            out.append(f"Guest helper {ROLES[r[7]]} #{r[5]}, image {r[6]} identified at "
                       f"{(r[3]-origin)/SECONDS:.3f}s; readiness dependency unresolved.")
    else:
        out.append("Guest helper identities: not retained; loading dependency unresolved.")
    operations = defaultdict(list)
    for r in by_event[104] + by_event[105]:
        operations[r[6]].append(r)
    messages = defaultdict(list)
    for r in by_event[107]:
        messages[r[6]].append(r)
    matched = 0
    for token, edges in messages.items():
        enqueues = [r for r in edges if r[8] == 1]
        dequeues = [r for r in edges if r[8] == 2]
        if len(edges) != 2 or len(enqueues) != 1 or len(dequeues) != 1:
            continue
        send, recv = enqueues[0], dequeues[0]
        if recv[3] < send[3] or loss:
            continue
        matched += 1
        # A matched message is not by itself a matched reply or a frame dependency.
        if matched <= 20:
            out.append(f"IPC message #{token}: process #{send[5]} to #{recv[5]}, "
                       f"queue residence {(recv[3]-send[3])/MS:.2f} ms; "
                       f"parent operations {send[7] or 'unknown'}/{recv[7] or 'unknown'}.")
    aliases = defaultdict(set)
    for r in by_event[111]:
        aliases[(r[5], r[6], r[8])].add(r[7])
    out.append(f"Thread identities: {sum(len(v) == 1 for v in aliases.values())} unique guest/sampler joins; "
               "missing joins remain unknown.")
    out.append(f"Speaker thread observations: {len(by_event[112])}; "
               f"helper worker coverage samples: {len(by_event[109])}; "
               f"worker runnable samples: {len(by_event[116])}.")
    complete = 0
    for edges in operations.values():
        if len(edges) != 2 or {r[2] for r in edges} != {104, 105}:
            continue
        start, end = sorted(edges, key=lambda r: r[2])
        if start[5] == end[5] and start[3] == end[3] and start[8] == end[7]:
            complete += 1
    out.append(f"IPC: {matched} unique enqueue/dequeue joins, {complete} complete trap spans, "
               f"{len(by_event[114])} observed send/receive phases; "
               "unmatched/cancelled exchanges and frame-release dependencies unresolved.")
    return out


def root_cause_coverage(by_event):
    """Fail closed on missing target observations, independently of unrelated loss."""
    out = []
    aliases = defaultdict(set)
    for r in by_event[111]:
        aliases[(r[5], r[6], r[8])].add(r[7])
    scheduler = defaultdict(list)
    for r in by_event[116]:
        scheduler[r[5]].append(r)
    writers = defaultdict(list)
    for r in by_event[112]:
        writers[r[5]].append(r)
    if not writers:
        out.append("Root-cause coverage FAIL: no audio writer enrollment retained.")
    for generation, rows in sorted(writers.items()):
        # Older captures also enrolled the format-opening thread. If the
        # retained first PCM total is later than an enrollment followed by a
        # second enrollment at PCM start, skip that proven pre-PCM opening.
        pcm = [q[3] for q in by_event[101] if q[5] == generation and q[6] > 0]
        if pcm and len(rows) > 1:
            first = min(pcm)
            before = [r for r in rows if r[3] <= first]
            if before:
                rows = [r for r in rows if r[3] >= before[-1][3]]
        # Reenrollment on a writer handoff can repeat the same identity many times.
        seen = set()
        for r in rows:
            identity = tuple(r[6:9])
            if identity in seen:
                continue
            seen.add(identity)
            ids = aliases[identity]
            samples = [q for ident in ids for q in scheduler[ident] if q[3] >= r[3]]
            checks = [q for q in by_event[122] if q[5] == generation and q[6] == r[7]]
            good = [q for q in checks if q[8] == 0 and q[7] in ids]
            failures = Counter(q[8] for q in checks if q[8] != 0)
            if len(ids) != 1 or not samples or not good or failures:
                out.append(f"Root-cause coverage FAIL: audio writer #{generation} alias #{r[7]}: "
                           f"{len(ids)} identity matches, {len(samples)} scheduler samples, "
                           f"{len(good)} successful target polls, failure statuses {dict(failures)}. "
                           "An empty trace does not establish an idle or unblocked writer.")
            else:
                out.append(f"Audio writer #{generation} alias #{r[7]}: {len(good)} successful direct polls; "
                           "interval/deadline and handoff completeness still require verification.")
            # Host-observed scheduling is diagnostic; the removed PCM QoS
            # repair and event 126 must never be expected or credited.
            effective = [q for q in by_event[125] if q[5] in ids and q[3] >= r[3]]
            if effective:
                host = effective[-1]
                nice = host[6] - (1 << 64) if host[6] >= (1 << 63) else host[6]
                out.append(f"Audio writer #{generation}: observed Linux nice={nice}, "
                           f"policy={host[7]}; not proof of continued PCM availability.")
            else:
                out.append(f"Audio writer #{generation}: effective host scheduler state unavailable.")

    compilers = {r[5] for r in by_event[41] if r[7] == 7}
    for owner in sorted(compilers):
        edges = [r for r in by_event[107] if r[5] == owner]
        attempts = [r for r in by_event[123] if r[6] == owner]
        ends = defaultdict(list)
        for edge in by_event[124]:
            ends[edge[5]].append(edge)
        matched = sum(len(ends[r[5]]) == 1 and ends[r[5]][0][3] >= r[3] and
                      ends[r[5]][0][6:] == r[6:] for r in attempts if r[7] and r[8])
        if attempts:
            out.append(f"Metal compiler #{owner}: {len(attempts)} reserved inbound intents, "
                       f"{matched} endpoint/image/port-lifetime matched terminal edges; "
                       "request/reply and readiness dependence not established.")
        if not edges:
            out.append(f"Root-cause coverage FAIL: Metal compiler #{owner} has zero observed IPC message edges.")
        else:
            out.append(f"Metal compiler #{owner}: {len(edges)} observed edges; no proven readiness dependency.")
    if not compilers:
        out.append("Root-cause coverage FAIL: no Metal compiler identity retained.")
    out.append("Root-cause coverage FAIL: no validated scene-content-change measurement; delivery is not scene FPS.")
    return out


def phase_findings(records, origin):
    out = []
    frames = [r[3] for r in records if r[2] == 81]
    queues = [r[3] for r in records if r[2] in (63, 71)]
    for attempt, baseline, start, end, next_open in capture_phases(records):
        if start is None:
            out.append(f"Tiny Town attempt {attempt}: invalid or missing opening marker.")
            continue
        if end is None:
            out.append(f"Tiny Town attempt {attempt}: opening marked at {(start-origin)/SECONDS:.2f} s. "
                       "No playable marker was recorded.")
        if end is not None:
            for phase, offset in (("early", 0), ("later", 20)):
                first = end + offset * SECONDS
                if next_open < first + 20 * SECONDS:
                    continue
                window = sorted((r[3], r[5]) for r in records
                                if r[2] == 81 and first <= r[3] < first + 20 * SECONDS)
                gaps = [(b[0]-a[0])/MS for a, b in zip(window, window[1:])]
                if gaps and len({g for _, g in window}) == 1:
                    out.append(f"Tiny You attempt {attempt}, {phase} 20s: {len(window)/20:.2f} delivered fps, "
                               f"{sum(d > 100 for d in gaps)} gaps >100 ms, p95 {percentile(gaps,.95):.2f}, "
                               f"p99 {percentile(gaps,.99):.2f}, max {max(gaps):.2f} ms.")
                else:
                    out.append(f"Tiny You attempt {attempt}, {phase}: insufficient continuous delivery evidence.")
        for label, lo, hi in (("Frenzy before Tiny Town", baseline, start),
                              ("Tiny Town loading", start, end),
                              ("Tiny Town after playable", end, next_open)):
            if lo is None or hi is None or lo >= hi:
                continue
            duration = (hi - lo) / SECONDS
            delivered = sum(lo <= t < hi for t in frames)
            observed = sum(lo <= t < hi for t in queues)
            out.append(f"{label} ({attempt}): {(lo-origin)/SECONDS:.2f}–{(hi-origin)/SECONDS:.2f} s, "
                       f"{duration:.2f} s; {delivered} applied frames, {observed} observed GPU submissions.")
    return out


def gpu_memory_findings(by_event):
    out = []
    modes = {1: "Vulkan driver allocation report", 2: "Vulkan heap budget estimate"}
    samples = defaultdict(dict)
    for row in by_event[88]:
        samples[(row[5], row[4])][row[6]] = (row[7], row[8])
    statuses = by_event[91]
    grouped = defaultdict(list)
    for row in statuses:
        if row[6] in modes:
            heaps = samples.get((row[5], row[4]))
            if heaps:
                grouped[(row[5], row[6])].append(heaps)
    for (host, mode), observations in sorted(grouped.items()):
        live = [sum(usage for usage, _ in heaps.values()) for heaps in observations]
        if max(live) == 0:
            out.append(f"{modes[mode]}, host {host}: all reported usage samples were zero.")
        else:
            out.append(f"{modes[mode]}, host {host}: {live[0]/2**20:.1f}–{live[-1]/2**20:.1f} MiB "
                       f"first/last, peak {max(live)/2**20:.1f} MiB ({len(live)} samples).")
        budgets = [sum(limit for _, limit in heaps.values()) for heaps in observations
                   if all(limit > 0 for _, limit in heaps.values())]
        if budgets:
            out.append(f"Vulkan reported heap budget, host {host}: minimum {min(budgets)/2**20:.1f} MiB.")
    if statuses and not grouped:
        out.append("Vulkan memory: no usable driver allocation report or heap budget samples.")
    for host in sorted({r[5] for r in statuses}):
        rows = [r for r in statuses if r[5] == host]
        lost = max(r[7] for r in rows)
        failures = max(r[8] for r in rows)
        if lost or failures:
            out.append(f"Vulkan memory tracking, host {host}: {lost} dropped/unknown allocation events, "
                       f"{failures} reported allocation failures (highest session counters).")
    pool = by_event[89]
    if any(r[7] for r in by_event[90]):
        out.append("Shared surface telemetry stopped after detecting inconsistent accounting.")
    if pool:
        peak = max((r[6] for r in by_event[90]), default=0)
        live = [r[6] for r in pool]
        out.append(f"Shared surface pool: {live[0]/2**20:.1f}–{live[-1]/2**20:.1f} MiB first/last, "
                   f"{max(live)/2**20:.1f} MiB sampled peak out of {pool[-1][5]/2**20:.1f} MiB capacity.")
        if peak:
            out.append(f"Shared surface allocation high-water mark through the final sample: {peak/2**20:.1f} MiB.")
        out.append(f"Shared surfaces awaiting release: peak {max(r[7] for r in pool)/2**20:.1f} MiB; "
                   f"peak {max(r[8] for r in pool)} surfaces occupied the pool.")
    return out


def device_findings(by_event, all_records):
    out = []
    capabilities = {(r[5], r[6]): r[7] for r in all_records if r[2] == 13}
    if capabilities:
        for kind, title in DEVICE_COUNTERS.items():
            values = [available for (item, _), available in capabilities.items() if item == kind]
            availability = "available" if values and all(values) else "partial" if any(values) else "unavailable"
            out.append(f"{title} source: {availability}.")
    hardware = defaultdict(list)
    for r in by_event[36]:
        hardware[(r[5], r[6])].append(r)
    for (kind, index), rows in sorted(hardware.items()):
        if kind == 1:
            out.append(f"GPU clocks: {min(r[7] for r in rows)/1e6:.1f}–{max(r[7] for r in rows)/1e6:.1f} MHz "
                       f"({len(rows)} sampled values).")
        elif kind == 2:
            busy = [100 * r[7] / r[8] for r in rows if r[8] > 0]
            if busy:
                out.append(f"GPU busy samples (KGSL driver windows): p95 {percentile(busy, .95):.2f}%, "
                           f"max {max(busy):.2f}% (n={len(busy)}).")
            else:
                out.append("GPU busy samples: no nonzero measurement windows.")
        elif kind == 3:
            out.append(f"GPU mapped memory: peak {max(r[7] for r in rows)/2**20:.1f} MiB.")
        elif kind == 4:
            out.append(f"CPU policy {index} clocks: {min(r[7] for r in rows)/1e3:.0f}–"
                       f"{max(r[7] for r in rows)/1e3:.0f} MHz.")
    names = {1: "CPU", 2: "memory", 3: "I/O"}
    for key, name in names.items():
        samples = [r for r in by_event[37] if r[5] == key]
        if len(samples) >= 2 and samples[-1][6] >= samples[0][6]:
            out.append(f"System {name} pressure: {(samples[-1][6] - samples[0][6])/1000:.2f} ms with tasks stalled "
                       "between first and last sample.")
    for event, label in ((34, "process storage"), (35, "Android UID network")):
        observed = defaultdict(list)
        for r in by_event[event]:
            observed[r[5]].append(r)
        for owner, samples in sorted(observed.items()):
            if len(samples) < 2:
                continue
            read, write = (samples[-1][k] - samples[0][k] for k in (6, 7))
            if min(read, write) < 0 or (event == 34 and read == write == 0):
                continue
            actor = f" #{owner}" if owner else ""
            out.append(f"{label}{actor}: {read} bytes read/received and {write} bytes written/sent "
                       "between retained samples.")
    coverage = by_event[39]
    if coverage:
        io = [r for r in coverage if r[5] == 1]
        out.append(f"Main-thread schedstat samples: {sum(r[7] for r in coverage)}/{sum(r[6] for r in coverage)}; "
                   f"process storage samples: {sum(r[8] for r in io)}/{sum(r[6] for r in io)} attempted.")
    sampler = [r[6]/MS for r in by_event[38] if r[6] >= 0]
    if sampler:
        out.append(f"Android sampler CPU time per poll: {duration_text(sampler)} (excludes native hook costs).")
    backlog = by_event[74]
    if backlog:
        out.append("GPU ring bytes awaiting consumption/observation: "
                   f"peak {max(r[6] for r in backlog)}/{max(r[7] for r in backlog)} bytes across sampled queues.")
    return out


def main_thread_findings(by_event, all_records, ticks):
    out = []
    roles = {r[5]: r[7] for r in all_records if r[2] == 41}
    for event, label in ((32, "main-thread CPU"), (33, "main-thread runnable wait")):
        rows = defaultdict(list)
        for r in by_event[event]:
            if roles.get(r[5]) in (1, 5, 6):
                rows[r[5]].append(r)
        for owner, samples in sorted(rows.items()):
            if len(samples) < 2 or (event == 32 and ticks <= 0):
                continue
            first, last = samples[0], samples[-1]
            field = 6 if event == 32 else 7
            delta = last[field] - first[field]
            if delta < 0:
                continue
            divisor = ticks if event == 32 else SECONDS
            out.append(f"{ROLES[roles[owner]]} #{owner} {label}: {delta/divisor:.3f} s "
                       f"over {(last[4]-first[4])/SECONDS:.2f} s.")
    coverage = defaultdict(lambda: [0, 0])
    for r in by_event[52]:
        total = coverage[(r[5], r[6])]
        total[0] += r[7]
        total[1] += r[8]
    for (owner, kind), (count, cpu) in sorted(coverage.items()):
        category = MAIN_CPU_CLASSES.get(kind) or GUEST_WAITS.get(kind - 10, "unknown")
        out.append(f"Selected main thread #{owner}, {category}: {cpu/MS:.3f} ms CPU across {count} samples "
                   "(categories may overlap).")
    return out



def causal_chain_findings(by_event):
    """Only process identity-matched diagnostic edges; never invent a missing producer."""
    out = []
    relays = defaultdict(dict)
    for kind in (128, 129):
        for r in by_event[kind]:
            relays[r[5]][kind] = r  # cumulative counters, last retained
    owners = {r[6]: r[7] for r in by_event[118] if r[6] and r[7]}
    owners.update({r[6]: r[5] for r in by_event[130] if r[6]})
    if relays:
        total_received = total_sent = total_lost = 0
        for token, counters in sorted(relays.items()):
            rx, loss = counters.get(128), counters.get(129)
            if not rx or not loss:
                out.append(f"Audio relay #{token}: incomplete retained byte/loss counter pair.")
                continue
            received, sent, pending = rx[6:9]
            without, backlog, disconnected = loss[6:9]
            missing = without + backlog + disconnected
            total_received += received
            total_sent += sent
            total_lost += missing
            # A partial snapshot can be between the two counter writes.
            out.append(f"Audio relay #{token} (owner #{owners.get(token, 0)}): "
                       f"{received} bytes received, {sent} forwarded, {pending} queued; "
                       f"{without} no-client, {backlog} over-backlog, {disconnected} "
                       f"disconnected-pending bytes. Totals may be sampled at different instants.")
        out.append(f"Audio relay observed totals: received={total_received}, forwarded={total_sent}, "
                   f"discarded={total_lost} bytes (distinct lifetimes; incomplete pairs excluded). "
                   "Pre-write CoreAudio callback timing remains unobservable.")
    else:
        out.append("Audio relay forwarding/discard join unavailable; cannot exclude kernel relay losses.")

    swaps = defaultdict(list)
    for r in by_event[131]:
        swaps[r[6]].append((r[7] >> 32, r[3], r[8]))
    spans = defaultdict(list)
    for r in by_event[132]:
        spans[r[6]].append((r[7] >> 32, max(0, r[4] - r[3])))
    if swaps:
        counts = Counter(stage for stages in swaps.values() for stage, _, _ in stages)
        seen = {token: {stage for stage, _, _ in rows} for token, rows in swaps.items()}
        accepted = sum(1 for stages in seen.values() if 1 in stages and 3 in stages and 4 in stages and 6 in stages)
        incomplete = sum(1 for stages in seen.values() if 1 in stages and 6 not in stages
                         and 8 not in stages and 9 not in stages)
        slow = sorted(((duration, token, stage) for token, rows in spans.items()
                       for stage, duration in rows), reverse=True)[:3]
        out.append(f"Framebuffer sampled swap chains: {len(swaps)} keys, "
                   f"{accepted} reached enqueue/dequeue/worker-end, "
                   f"{incomplete} incomplete (record loss or outstanding work possible); "
                   f"stages={dict(sorted(counts.items()))}.")
        for duration, token, stage in slow:
            out.append(f"Framebuffer swap #{token} stage {stage}: {duration/MS:.2f} ms "
                       "measured span (stage 5 worker, stage 7 explicit GPU event wait).")
        out.append("Unsampled swaps, coalescing, repeated scene content and pre-SwapEnd guest work "
                   "are not proven by these records.")
    else:
        out.append("Framebuffer SwapEnd-to-worker causal chain unavailable in retained records.")

    reply = defaultdict(dict)
    for r in by_event[133]:
        stage = r[8] >> 32
        key = r[6]
        if stage in (1, 2, 3):
            reply[key].setdefault(stage, []).append(r)
    delays = sorted(((r[4] - r[3], r[6], r[7]) for r in by_event[134]), reverse=True)
    if reply:
        complete = sum(bool(row.get(1) and row.get(2) and row.get(3))
                       for row in reply.values())
        out.append(f"Loading candidate IPC reply-port generations: {len(reply)} observed, "
                   f"{complete} have request, service reply enqueue and selected-client receive. "
                   "Incomplete pairs and non-critical background requests are not loading causes.")
    else:
        out.append("Loading request→service reply→client receive correlation unavailable.")
    if delays:
        longest, port, thread = delays[0]
        out.append(f"Selected app/WebKit IPC: {len(delays)} long wait spans, longest "
                   f"{longest/MS:.2f} ms on port-generation {port}, thread #{thread}. "
                   "A wait overlap alone does not establish a playable-readiness dependency.")
    else:
        out.append("Selected app/WebKit long reply waits not observed; game-internal readiness "
                   "cannot be inferred.")
    return out

def describe(session, window=None):
    header, records, coverage, invalid = session
    origin = header["origin"]
    renderers = select_renderers(records)
    all_records = records
    if window:
        lo, hi = (origin + int(s * SECONDS) for s in window)
        records = [r for r in all_records if r[3] <= hi and r[4] >= lo]
    elif records:
        lo, hi = records[0][3], records[-1][4]
    else:
        lo = hi = origin
    by_event = defaultdict(list)
    for r in records:
        if r[0] != 5:  # The incident reserve duplicates slow records.
            by_event[r[2]].append(r)
    out = [f"Boot {header['boot']}, seconds {(lo-origin)/SECONDS:.2f} to {(hi-origin)/SECONDS:.2f}"]
    partitions = 6 if header["schema"] == 1 else 8
    if len(coverage) != partitions or invalid:
        out.append(f"Snapshot incomplete, {len(coverage)}/{partitions} partition summaries, {invalid} invalid rows.")
    if coverage.get(6, {}).get("dropped"):
        out.append("Attribution journal filled. Some later lifecycle mappings are missing.")
    loss = {p: tuple(row.get(k, 0) for k in ("overwritten", "missing", "dropped"))
            for p, row in coverage.items()}
    if any(any(values) for values in loss.values()):
        out.append(f"Retention/loss (overwritten, missing, dropped) by partition: {loss}")
    out.extend(cadence_evidence(by_event, origin))
    anchors = by_event[20]
    if len(anchors) > 1:
        values = [r[7] - r[3] for r in anchors]
        if max(values) - min(values) > 100 * MS:
            out.append("Elapsed-realtime offset changed. Treat intervals across suspend or clock discontinuity separately.")
    cache = {1: "retained", 2: "reset requested and cleanup returned", 3: "reset failed"}
    if by_event[7]:
        out.append(f"Shader cache policy outcome: {cache.get(by_event[7][-1][6], 'unknown')}.")
    else:
        out.append("Shader cache outcome unavailable in this window.")
    if by_event[11] and by_event[11][-1][8]:
        out.append("Detailed Record logs was also enabled. Its overhead may affect timing.")

    # TOUCH_WRITE carries the write-start clock in field c (r[8]).
    writes = [(r[8] - r[3]) / MS for r in by_event[26] if r[8] >= r[3]]
    sockets = [(r[4] - r[3]) / MS for r in by_event[27]]
    if writes:
        rejected = sum(r[7] == 0 for r in by_event[25])
        errors = sum(r[7] != 0 for r in by_event[27])
        out.append(f"Touch outbox residence: {duration_text(writes)}. Socket writes: "
                   f"{duration_text(sockets)}. Rejected touches {rejected}, write errors {errors}.")
    else:
        out.append("No timed touch writes in this window. Use touch records to choose movement windows.")
    touches = by_event[25]
    if touches:
        first, last = (touches[0][3] - origin) / SECONDS, (touches[-1][3] - origin) / SECONDS
        out.append(f"Touch activity spans {first:.2f}–{last:.2f} s. "
                   f"Kernel panel input reads observed: {len(by_event[48])}.")
    for kind, label in ((69, "host relay successful delivery"), (80, "Android received"),
                        (81, "Android applied"), (83, "Android transaction completion"),
                        (28, "software bitmap callback")):
        good = [r for r in by_event[kind] if kind != 69 or r[7] == 1]
        by_generation = gaps(good, kind)
        if good:
            stats = ", ".join(f"{generation}: {duration_text(values)}"
                              for generation, values in sorted(by_generation.items()))
            out.append(f"{label}: {len(good)} events, gaps by generation [{stats}].")
    if by_event[82]:
        out.append(f"Native display drops: {len(by_event[82])}; invalid target {sum(r[8] != 0 for r in by_event[82])}.")
    out.append("Display timings describe delivery and transactions. The recorder has no visible-content cadence signal.")

    foreground = set()
    for queue, (process, role) in sorted(renderers.items()):
        if role == 1:
            foreground.add(queue)
        if role not in (1, 5, 6):
            continue
        submissions = {r[6]: r for r in by_event[63] + by_event[71] if r[5] == queue}
        completions = [r for r in by_event[64] if r[5] == queue]
        durations = [(r[8] - r[7]) / MS for r in completions if 0 < r[7] <= r[8] <= r[4]]
        observed = [(r[4] - r[8]) / MS for r in completions if 0 < r[7] <= r[8] <= r[4]]
        matched = [r for r in completions if r[6] in submissions]
        published = [r for r in submissions.values() if r[2] == 71]
        publication_delay = [(r[7] - submissions[r[6]][3]) / MS for r in matched
                             if submissions[r[6]][2] == 71 and submissions[r[6]][3] <= r[7] <= r[8] <= r[4]]
        if role == 6 and not submissions and not completions:
            continue
        times = sorted(r[3] for r in submissions.values())
        sub_gaps = [(b - a) / MS for a, b in zip(times, times[1:])]
        out.append(f"Queue {queue}, {ROLES[role]} #{process}: {len(submissions)} observed submissions "
                   f"({len(published)} at host publication), {len(completions)} completions, "
                   f"{len(matched)} matched by queue and command sequence. Submission gaps "
                   f"{duration_text(sub_gaps)}. GPU command duration {duration_text(durations)}. "
                   f"End-to-observation {duration_text(observed)}. Host publication to execution "
                   f"{duration_text(publication_delay)}.")
    if not foreground:
        out.append("Selected renderer unverified. Guest and GPU aggregates cannot identify its frame production.")
    if by_event[66]:
        out.append(f"GPU ring loss or invalid timing records: {dict(Counter(r[6] for r in by_event[66]))}.")

    cpu = defaultdict(list)
    for r in by_event[22]:
        cpu[r[5]].append(r)
    ticks = header.get("cpu_ticks_per_second", 0)
    if ticks > 0:
        totals = [(rows[-1][6] - rows[0][6], ident) for ident, rows in cpu.items() if len(rows) > 1]
        if totals:
            out.append("Top process CPU time deltas in seconds: "
                       + ", ".join(f"#{ident} {total/ticks:.3f}" for total, ident in sorted(totals, reverse=True)[:5]) + ".")
    if by_event[21]:
        thermal = sorted({r[6] for r in by_event[21] if r[6] >= 0})
        out.append(f"Thermal status values: {thermal or 'unavailable'}. "
                   f"Low-memory samples: {sum(r[8] != 0 for r in by_event[21])}.")
    if by_event[29]:
        out.append(f"Sampled lazy-store fetched byte deltas: {sum(max(0, r[6]) for r in by_event[29])}. "
                   "This counter covers firmware-store traffic.")

    endpoints = ((43, 44, "compatibility/fault sample", {1: "ISA handler", 2: "fault fetch attempt", 3: "page rewrite"}),
                 (45, 46, "lazy-store request", {1: "blocking request"}),
                 (50, 51, "guest sampled wait", GUEST_WAITS),
                 (67, 68, "host wait", HOST_WAITS))
    spans = defaultdict(list)
    pending = []
    for first, last, label, categories in endpoints:
        all_completed = {r[7] for r in all_records if r[2] == last and r[4] <= hi}
        for r in by_event[first]:
            if r[7] not in all_completed and not any(loss.get(r[0], (0, 0, 0))):
                if hi - r[3] > 50 * MS:
                    pending.append((hi - r[3], label, r[5]))
        kept = {}
        for r in records:
            if r[2] == last:
                key = (r[5], r[7])
                kept[key] = r
        for r in kept.values():
            category = r[6] if last == 68 else r[8]
            spans[label + "/" + categories.get(category, "unknown")].append((r[4] - r[3]) / MS)
    for label, values in sorted(spans.items(), key=lambda item: max(item[1]), reverse=True)[:8]:
        out.append(f"{label}: {duration_text(values)}.")
    if pending:
        duration, label, actor = max(pending)
        out.append(f"Oldest start without a retained completion: {label}, actor #{actor}, {duration/MS:.2f} ms. "
                   "This can indicate an active wait or a process exit.")

    totals = defaultdict(lambda: [0, 0])
    for r in by_event[87]:
        event = r[6]
        bucket = totals[event]
        bucket[0] += r[7]
        bucket[1] = max(bucket[1], r[8])
    for kind, label in ((69, "host frame sends"), (80, "Android frame receipts"), (81, "Android frame applies")):
        if kind in totals:
            count, largest = totals[kind]
            out.append(f"Retained {label} summaries: {count} events, maximum inter-event gap {largest/MS:.2f} ms.")
    sampled = [(key, total) for key, total in totals.items() if key >= 100]
    if sampled:
        names = {43: {1: "ISA handler", 2: "fault fetch", 3: "page rewrite"}, 50: GUEST_WAITS}
        metrics = []
        for key, (count, largest) in sorted(sampled):
            group, kind = divmod(key, 100)
            label = names.get(group, {}).get(kind, "unknown")
            metrics.append(f"{label}: {count} samples, max {largest/MS:.2f} ms")
        out.append("Guest interval summaries: " + "; ".join(metrics) + ".")
    missing = [name for name, usable in (
        ("foreground identity", bool(foreground)),
        ("guest CPU counters", any(len(rows) > 1 for rows in cpu.values())),
        ("input transport", bool(writes and sockets)),
        ("foreground GPU submit and completion", all(any(r[5] in foreground for r in by_event[e])
                                                    for e in (63, 64)) or
         (any(r[5] in foreground for r in by_event[71]) and any(r[5] in foreground for r in by_event[64]))),
        ("display pipeline", bool(by_event[28] or (by_event[80] and (by_event[81] or by_event[82])))),
        ("guest timed resource boundaries", bool(by_event[46] or by_event[51])),
    ) if not usable]
    if missing:
        out.append("Evidence missing in this window: " + ", ".join(missing) + ".")
    direct, relayed = display_matches(by_event, all_records)
    out.extend(describe_display_matches(by_event, direct, relayed))
    out.extend(wait_overlaps(by_event, origin))
    out.extend(audio_findings(by_event, origin))
    out.extend(diagnostic_findings(by_event, coverage, invalid, origin))
    out.extend(root_cause_coverage(by_event))
    out.extend(causal_chain_findings(by_event))
    if by_event[127]:
        out.append(f"Native FJCVTZS: {len(by_event[127])} successful site-publication milestones.")
    if by_event[98]:
        out.append(f"Fast conversion dispatch: {len(by_event[98])} sampled FJCVTZS entries.")
    out.extend(phase_findings(all_records, origin))
    out.extend(device_findings(by_event, all_records))
    out.extend(gpu_memory_findings(by_event))
    out.extend(main_thread_findings(by_event, all_records, ticks))
    out.extend(isa_findings(by_event[92], by_event[93], all_records, lo, hi, origin, coverage, ticks))
    patches = defaultdict(int)
    aliases = defaultdict(int)
    for r in by_event[94]:
        if r[6] == 0 and r[7] == 1:
            aliases[r[5]] += 1
        elif r[6] > 0:
            patches[r[5]] = max(patches[r[5]], r[6])
    for actor in sorted(set(patches) | set(aliases)):
        out.append(f"JIT PAuth #{actor}: at least {patches[actor]} branch/return patches (cumulative milestone); "
                   f"{aliases[actor]} retained verified alias enrollments.")
    lifecycle = defaultdict(Counter)
    for r in by_event[95]:
        actor, a, b, c = r[5:9]
        kind = c & 255
        if kind == 4:
            out.append(f"JIT PAuth #{actor}: requested={a}, effective={b}.")
        elif kind == 6:
            out.append(f"JIT PAuth #{actor}: sampled miss milestone {b}, PC {a:#x}, tracker state {c >> 8} (0 untracked, 1 origin, 2 pending, 3 ready).")
        elif kind == 9:
            out.append(f"JIT PAuth #{actor}: missed-PC host VMA {a:#x}+{b:#x}, prot={(c >> 8) & 7}, shared={bool(c & 2048)}.")
        elif kind == 10:
            out.append(f"JIT PAuth #{actor}: historical missed-PC VMA unavailable for {a:#x}, scanned {b} bytes.")
        elif kind in (12, 13, 14):
            label = {12: "applied", 13: "rejected", 14: "no matching tracked pair"}[kind]
            old_current = (c >> 12) & 7
            old_max = (c >> 16) & 7
            reason = (c >> 24) & 255
            out.append(f"JIT maximum #{actor}: {label} {a:#x}+{b:#x}; requested={(c >> 8) & 7}, "
                       f"current={old_current}, previous maximum={old_max}, reason={reason}.")
        elif kind == 15:
            out.append(f"JIT maximum #{actor}: pair generation {a}, event sample {b}, reason={(c >> 8) & 255}.")
        else:
            lifecycle[actor][kind] += 1 if kind != 3 else a
    for actor, counts in sorted(lifecycle.items()):
        out.append(f"JIT PAuth #{actor}: origins={counts[1]}, shared candidates={counts[2]}, protection activations={counts[3]}, origin rejects={counts[7]}, candidate rejects={counts[8]}.")
    slow_main = [r for r in records if r[2] == 53]
    if slow_main:
        row = max(slow_main, key=lambda r: r[4]-r[3])
        label = MAIN_CPU_CLASSES.get(row[6]) or GUEST_WAITS.get(row[6] - 10, "unknown")
        out.append(f"Longest retained sampled main-thread {label}: {(row[4]-row[3])/MS:.2f} ms wall, "
                   f"{row[7]/MS:.2f} ms CPU at {(row[3]-origin)/SECONDS:.2f} s.")
    findings = candidates(by_event, renderers, coverage, origin, [*direct.values(), *relayed.values()])
    out.extend(findings)
    if not findings:
        out.append(FAILURE)
    out.append("Compare the affected interval with a smoother interval in the same scene. "
               "Overlapping waits are candidates for investigation.")
    return "\n".join(out)


def isa_instruction(word, pc):
    # Masks mirror the pinned compatibility implementation. Unknown words are
    # retained as hex, not silently attributed to JavaScriptCore.
    if word & 0xfffffc00 == 0x1e7e0000:
        return "FJCVTZS"
    if word & 0xffe0fc00 == 0x9ac03000:
        return "PACGA"
    if 0x180000000 <= pc < 0x310000000 and word & 0xffff8000 == 0x8000:
        return "PACGA (soft UDF encoding)"
    reg = word & 0xffffffe0
    if reg in (0xd53be000, 0xd53be020, 0xd53be040):
        return {0xd53be000: "CNTFRQ_EL0", 0xd53be020: "CNTPCT_EL0",
                0xd53be040: "CNTVCT_EL0"}[reg]
    if word & 0x3ffffc00 == 0x38bfc000:
        return "LDAPR"
    if (word in (0xd65f0bff, 0xd65f0fff) or
            word & 0xffdff800 in (0xd71f0800, 0xd61f0800) or
            word & 0xffffe000 in (0xdac10000, 0xdac12000) or
            reg in (0xdac143e0, 0xdac147e0) or word & 0xff200400 == 0xf8200400):
        return "address PAuth"
    if word & 0xff000000 == 0xce000000:
        return "SHA3-family encoding"
    return f"unclassified 0x{word:08x}"


def isa_findings(rows, splits, all_records, lo, hi, origin, coverage, ticks):
    if not rows:
        return []
    roles = defaultdict(list)
    for r in all_records:
        if r[2] == 41:
            roles[r[5]].append((r[4], r[7]))
    out = ["Sampled ISA attempts (mean stride 4096; estimated counts, not exact; "
           "CPU covers the in-handler body only, excluding signal delivery/return)."]
    loss = coverage.get(2, {})
    if any(loss.get(k, 0) for k in ("overwritten", "missing", "dropped")):
        out.append("ISA sample partition has retention loss: totals are retained samples only.")
    buckets = defaultdict(list)
    for r in rows:
        leader = bool(r[7] & (1 << 32))
        label = isa_instruction(r[7] & 0xffffffff, r[6])
        role = next((kind for at, kind in reversed(roles[r[5]]) if at <= r[3]), 0)
        buckets[(r[5], role, leader, label)].append(r)
    # Rank by count and show total sampled CPU separately; one address is not
    # assumed to be a framework or a JIT allocation without a matching cache map.
    for (pid, role, leader, label), samples in sorted(
            buckets.items(), key=lambda pair: len(pair[1]), reverse=True)[:20]:
        cpu = [r[8] for r in samples if 0 <= r[8] < (1 << 63)]
        pcs = Counter(r[6] for r in samples)
        pc, count = pcs.most_common(1)[0]
        region = "shared-cache address range" if 0x180000000 <= pc < 0x310000000 else "outside cache range"
        cpu_text = (f"{sum(cpu)/MS:.3f} ms sampled CPU ({len(cpu)}/{len(samples)} timed)"
                    if cpu else "CPU timing unavailable")
        if len(cpu) == len(samples):
            cpu_text += f", ~{sum(cpu)*4096/SECONDS:.3f} s estimated in-handler CPU"
        out.append(f"ISA #{pid} {ROLES.get(role, 'unknown')} "
                   f"{'main' if leader else 'worker'}: {label}, {len(samples)} samples "
                   f"(~{len(samples)*4096:,} attempts), {cpu_text}; "
                   f"top PC 0x{pc:x} ({count}, {region}).")
    seconds = max(0, hi - lo) / SECONDS
    if seconds:
        out.append(f"ISA estimate across this {seconds:.2f} s report window: "
                   f"~{len(rows)*4096/seconds:,.0f} attempts/s (all sampled actors).")
    for pid, _ in Counter(r[5] for r in rows).most_common(2):
        stat = [r for r in splits if r[5] == pid]
        if len(stat) > 1 and ticks > 0:
            user = stat[-1][6] - stat[0][6]
            system = stat[-1][7] - stat[0][7]
            if user >= 0 and system >= 0:
                out.append(f"ISA #{pid} leader CPU split: {user/ticks:.3f} s user, "
                           f"{system/ticks:.3f} s kernel across "
                           f"{(stat[-1][4]-stat[0][4])/SECONDS:.2f} s. "
                           "Kernel CPU includes all syscalls and signals, not just ISA traps.")
        timeline = Counter((r[3] - origin)//(10*SECONDS) for r in rows if r[5] == pid)
        out.append(f"ISA #{pid} retained samples per 10 s: " + ", ".join(
            f"{k*10}s={v}" for k, v in sorted(timeline.items())))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export", type=Path)
    parser.add_argument("--window", nargs=2, type=float, metavar=("START_SECONDS", "END_SECONDS"))
    args = parser.parse_args()
    if args.window and (not all(map(math.isfinite, args.window)) or not 0 <= args.window[0] < args.window[1]):
        parser.error("window must be nonnegative start followed by later end")
    try:
        with zipfile.ZipFile(args.export) as archive:
            entries = [e for e in archive.infolist()
                       if e.filename in ("performance-current.jsonl", "performance-previous.jsonl")]
            if not entries:
                raise ValueError("the archive has no performance recorder entries")
            if len(entries) > 2 or len({e.filename for e in entries}) != len(entries):
                raise ValueError("duplicate performance entries")
            for entry in entries:
                if entry.file_size > MAX_ENTRY:
                    raise ValueError(f"{entry.filename} exceeds the size limit")
                with archive.open(entry) as stream:
                    print(describe(read_session(stream), args.window))
    except (OSError, KeyError, TypeError, ValueError, OverflowError, zipfile.BadZipFile) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
