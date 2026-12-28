#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize bounded IpaEngine recorder entries from the ordinary Share logs ZIP."""

import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import zipfile

MS = 1_000_000
SECONDS = 1_000_000_000
MAX_ENTRY = 112 * 1024 * 1024
MAX_RECORDS = 512000
ROLES = {1: "selected guest executable", 2: "guest", 5: "WebKit", 6: "compositor or board"}
GUEST_WAITS = {1: "Mach IPC", 2: "Mach semaphore", 3: "event/poll", 4: "thread synchronization",
               5: "file open/read", 6: "network syscall", 7: "read (file or socket)"}
HOST_WAITS = {1: "GPU block release", 2: "pipeline create request", 3: "surface writer wait",
              4: "surface block release", 5: "display swap", 6: "display buffer wait"}
FAILURE = "The first recurring delay remains unresolved."


def read_session(stream):
    header = json.loads(stream.readline(8192))
    schema = header.get("schema")
    if schema not in (1, 2) or header.get("clock") != "monotonic_ns":
        raise ValueError("unsupported performance schema or clock")
    partitions = 6 if schema == 1 else 8
    records, coverage, invalid = [], {}, 0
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
            if partition not in range(partitions) or seq < 1 or not 0 < start <= end or not 1 <= event <= 87:
                raise ValueError("invalid record bounds")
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


def candidates(by_event, renderers, all_records, coverage, origin):
    result = []
    host_processes = {r[6]: r[5] for r in all_records if r[2] == 60 and r[6]}
    direct_links = {r[5]: host_processes[r[7]] for r in all_records if r[2] == 85 and r[7] in host_processes}
    sent = {(r[5], r[6]): r for r in by_event[69] if r[7] == 1}
    received = {}
    for r in by_event[80]:
        host = direct_links.get(r[5])
        wire_id = (host, r[6])
        if host and wire_id in sent:
            received[(r[5], r[6])] = r
    applied = [r for r in by_event[81] if (r[5], r[6]) in received]
    if received:
        result.append(f"Direct relay joins: {len(received)} received and {len(applied)} applied, "
                      "using peer identity and the frame packet sequence.")
    slots_lost = any(coverage.get(3, {}).get(key, 0) for key in ("missing", "dropped"))
    for queue, (owner, role) in renderers.items():
        if role != 1:
            continue
        submissions = sorted((r for r in by_event[63] + by_event[71] if r[5] == queue), key=lambda r: r[3])
        completions = [r for r in by_event[64] if r[5] == queue]
        joined = {r[6] for r in completions}
        spans = [(b[3] - a[3], a, b) for a, b in zip(submissions, submissions[1:])]
        if len(submissions) >= 5 and spans and not slots_lost and not any(r[5] == queue for r in by_event[66]):
            length, first, second = max(spans, key=lambda pair: pair[0])
            before = [r for r in submissions if r[3] <= first[3]]
            in_gap = [r for r in completions if first[3] < r[4] < second[3]]
            pending_then = {r[6] for r in before} - {
                r[6] for r in completions if r[4] < second[3]}
            if length >= 50 * MS and len(before) >= 2 and not pending_then and joined and in_gap:
                at = (first[3] - origin) / SECONDS
                result.append(f"Queue {queue} (process #{owner}) had a {length/MS:.1f} ms gap at {at:.2f} s. "
                              "Observed earlier submissions had completed by the next submission. "
                              "Investigate upstream production if this coincides with the reported stall.")
        submitted = {r[6] for r in submissions}
        execution = [(r[8] - r[7], r) for r in completions if r[6] in submitted and 0 < r[7] <= r[8] <= r[4]]
        if execution:
            elapsed, record = max(execution, key=lambda pair: pair[0])
            if elapsed >= 50 * MS:
                at = (record[7] - origin) / SECONDS
                result.append(f"Queue {queue} had a {elapsed/MS:.1f} ms command execution interval at {at:.2f} s. "
                              "Check workload or device contention in that interval.")
    if applied:
        elapsed, r = max(((r[3] - received[(r[5], r[6])][3], r) for r in applied), key=lambda pair: pair[0])
        if elapsed >= 50 * MS:
            at = (r[3] - origin) / SECONDS
            result.append(f"A matched frame took {elapsed/MS:.1f} ms from Android receive to apply at {at:.2f} s. "
                          "Check intended pacing and queue activity around that frame.")
    return result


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
        if role not in (1, 5):
            continue
        submissions = {r[6]: r for r in by_event[63] + by_event[71] if r[5] == queue}
        completions = [r for r in by_event[64] if r[5] == queue]
        durations = [(r[8] - r[7]) / MS for r in completions if 0 < r[7] <= r[8] <= r[4]]
        observed = [(r[4] - r[8]) / MS for r in completions if 0 < r[7] <= r[8] <= r[4]]
        matched = [r for r in completions if r[6] in submissions]
        published = [r for r in submissions.values() if r[2] == 71]
        publication_delay = [(r[7] - submissions[r[6]][3]) / MS for r in matched
                             if submissions[r[6]][2] == 71 and submissions[r[6]][3] <= r[7] <= r[8] <= r[4]]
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
    findings = candidates(by_event, renderers, all_records, coverage, origin)
    out.extend(findings)
    if not findings:
        out.append(FAILURE)
    out.append("Compare the affected interval with a smoother interval in the same scene. "
               "Overlapping waits are candidates for investigation.")
    return "\n".join(out)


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
