#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Strict, machine-readable three-domain assessment from one normal Share logs ZIP.

All joins require a shared identity and a valid sequence. Missing telemetry is
reported, never reconstructed from nearby timestamps alone. This is an offline
companion to report.py, not a second on-device recorder.
"""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import zipfile

from report import MS, SECONDS, ROLES, capture_phases, read_session, describe, MAX_ENTRY

EVENTS = ("audio", "gameplay", "loading")


def _events(records):
    result = defaultdict(list)
    for row in records:
        if row[0] != 5:
            result[row[2]].append(row)
    for rows in result.values():
        rows.sort(key=lambda r: (r[3], r[1]))
    return result


def _index(rows, key):
    indexed = defaultdict(list)
    for row in rows:
        indexed[key(row)].append(row)
    return indexed


def _one(rows):
    return rows[0] if len(rows) == 1 else None


def _newest(rows):
    return max(rows, key=lambda r: (r[3], r[1])) if rows else None


def _round_ns(start, end):
    return round((end - start) / MS, 3) if end >= start else None


def _status_metadata(contents, recorder_boot):
    # Device metadata travels in the same Share logs ZIP, never a second session.
    # The selected setting and JIT request alone do not establish activation.
    result = {"source_revision": None, "build": None, "installed_version": None,
              "app_version": None, "idroid_pin": None,
              "recorder_boot": None, "recorder_applied": None,
              "boot_join_verified": False, "missing": []}
    if not contents:
        result["missing"].append("device.txt / build provenance unavailable")
        return result
    # This is an internal boot/source-consistency gate, not a signature or an
    # independent guarantee that self-reported ZIP metadata is authentic.
    seen = set()
    duplicates = set()
    for line in contents.splitlines():
        line = line.strip()
        key = None
        value = None
        if line.startswith("App version: "):
            key, value = "app_version", line.partition(": ")[2]
        elif line.startswith("- iDroid: "):
            key, value = "installed_version", line.partition(": ")[2]
        elif line.startswith("Build: "):
            key, value = "build", line.partition(";")[0][7:]
            if "; iDroid pin: " in line:
                pin = line.split("; iDroid pin: ", 1)[1]
                if "idroid_pin" in seen:
                    duplicates.add("idroid_pin")
                seen.add("idroid_pin")
                result["idroid_pin"] = pin
        elif line.startswith("Source revision: "):
            key = "source_revision"
            revision = line.partition(": ")[2].strip()
            value = revision if re.fullmatch(r"[0-9a-f]{40}", revision) else None
        elif line.startswith("Recorder boot: "):
            key = "recorder_boot"
            try:
                value = int(line.split(":", 1)[1].strip())
            except ValueError:
                value = None
        elif line.startswith("Recorder applied: "):
            key, value = "recorder_applied", {
                "true": True, "false": False
            }.get(line.partition(": ")[2].strip().lower())
        if key:
            if key in seen:
                duplicates.add(key)
            seen.add(key)
            result[key] = value
    # These schema-3 builds use the same boot identity fields. Future versions
    # must opt in with a real export contract. Only 20 and 21 omit App version.
    supported = {f"0.3.{minor}" for minor in range(20, 31)}
    requires_app_version = result["build"] not in ("0.3.20", "0.3.21")
    result["boot_join_verified"] = bool(
        not duplicates and result["source_revision"] and
        result["build"] in supported and
        result["build"] == result["installed_version"] and
        (not requires_app_version or result["app_version"] == result["build"]) and
        result["idroid_pin"] == "4dd8a9ade0fcb81839612122e55c1730877cf5cc" and
        result["recorder_boot"] and
        result["recorder_boot"] == recorder_boot and
        result["recorder_applied"] is True)
    if duplicates:
        result["missing"].append("duplicated provenance fields: " + ", ".join(sorted(duplicates)))
    if not result["boot_join_verified"]:
        result["missing"].append("exact build/source and active recorder boot are not jointly verified")
    return result



def _writer_queue_observations(by, speaker, writer, host_aliases, start, finish, probe_rows, origin):
    """Exact-writer Linux schedstat deltas, never raw cumulative totals.

    Event 122 status=0 verifies the registered speaker, writer and Linux
    thread identity immediately after the 116 scheduler sample. Event 97/10
    identifies the downstream re-prime time; overlap does not prove cause.
    """
    result = {
        "writer_scheduler_samples": 0, "verified_queue_intervals": 0,
        "max_writer_queue_ms": None, "min_writer_queue_ms": None,
        "max_writer_queue_interval": None, "writer_queue_at_reprime_ms": None,
        "reprime_overlapping_queue_intervals": 0, "writer_queue_intervals": [],
    }
    if writer is None or len(host_aliases) != 1:
        return result
    alias = next(iter(host_aliases))
    polls = [r for r in by[122] if r[5] == speaker and r[6] == writer[7]
             and r[7] == alias and start <= r[3] <= finish]
    samples = []
    for r in by[116]:
        if r[5] != alias or not start <= r[3] <= finish:
            continue
        poll = _one([p for p in polls if 0 <= p[3] - r[3] <= 250 * MS])
        if poll and poll[8] == 0:
            samples.append(r)
    result["writer_scheduler_samples"] = len(samples)
    reprime_times = [r[3] for r in probe_rows if r[6] == 10]
    intervals = []
    for before, after in zip(samples, samples[1:]):
        span = after[3] - before[3]
        run = after[6] - before[6]
        queued = after[7] - before[7]
        slices = after[8] - before[8]
        if span <= 0 or min(run, queued, slices) < 0:
            continue  # counter reset, stale sample, or changed thread
        overlaps = sum(before[3] <= t <= after[3] for t in reprime_times)
        intervals.append({
            "start_s": round((before[3] - origin) / SECONDS, 3),
            "end_s": round((after[3] - origin) / SECONDS, 3),
            "sample_span_ms": round(span / MS, 3),
            "queued_ms": round(queued / MS, 3),
            "running_ms": round(run / MS, 3),
            "slices": slices, "overlapping_exact_reprime_events": overlaps,
        })
    result["writer_queue_intervals"] = intervals
    result["verified_queue_intervals"] = len(intervals)
    if intervals:
        worst = max(intervals, key=lambda interval: interval["queued_ms"])
        result["max_writer_queue_ms"] = worst["queued_ms"]
        result["min_writer_queue_ms"] = min(interval["queued_ms"] for interval in intervals)
        result["max_writer_queue_interval"] = worst
        overlapping = [interval for interval in intervals
                       if interval["overlapping_exact_reprime_events"]]
        if overlapping:
            result["writer_queue_at_reprime_ms"] = max(
                interval["queued_ms"] for interval in overlapping)
            result["reprime_overlapping_queue_intervals"] = len(overlapping)
    return result


def _counter_pairs(inputs, losses):
    # A totals() call emits 135 then 136 from the same single relay thread.
    # Pair only adjacent snapshots, not arbitrary latest cumulative values.
    ordered = sorted(inputs + losses, key=lambda r: (r[3], r[1]))
    pairs = []
    for a, b in zip(ordered, ordered[1:]):
        if a[2] != 135 or b[2] != 136 or not 0 <= b[3] - a[3] <= 10 * MS:
            continue
        if min(*a[6:9], *b[6:8]) < 0 or a[6] != a[7] + a[8] + b[6] + b[7]:
            continue
        if pairs:
            prev_a, prev_b = pairs[-1]
            if any(x < y for x, y in zip((a[6], a[7], b[6], b[7]),
                                         (prev_a[6], prev_a[7], prev_b[6], prev_b[7]))):
                continue  # same connection counters cannot reset
        pairs.append((a, b))
    return pairs


def _time_s(t, origin):
    return round((t - origin) / SECONDS, 3) if t is not None else None


def _audio(by, coverage, origin):
    links = by[118]
    paired = []
    ambiguous = []
    incidents = []
    # 129 is cumulative for a speaker, including periods with NO socket.
    # Do not count the same cumulative number again for every connection.
    no_client = []
    for speaker in sorted({r[5] for r in by[129] if r[5]}):
        samples = [r for r in by[129] if r[5] == speaker]
        opens = [r for r in by[106] if r[5] == speaker and r[8] == 1]
        previous = None
        for row in samples:
            prior = previous[6] if previous else 0
            start = previous[3] if previous else opens[0][3] if len(opens) == 1 else None
            if row[6] < prior:
                # Same-generation cumulative counters may not reset. Stop
                # attribution rather than double-count a later value.
                break
            if row[6] > prior:
                no_client.append({"speaker": speaker, "start_s": _time_s(start, origin),
                                  "end_s": _time_s(row[3], origin),
                                  "discarded_bytes": row[6]-prior,
                                  "classification": "observed",
                                  "first_observable_stage": "speaker relay: no Android client",
                                  "missing": ["exact loss time within cumulative interval",
                                              "upstream CoreAudio callback and impact on playback"]})
            previous = row
    incidents.extend(no_client)
    for link in links:
        connection, speaker, server, app = link[5:9]
        closed = [r for r in by[119] if r[5] == connection and r[8] == speaker and r[3] >= link[3]]
        close = _one(closed)
        later = [r[3] for r in links if r[5] != connection
                 and r[6] == speaker and r[3] > link[3]]
        finish = close[3] if close else min(later) if later else float("inf")
        # AudioTrack can drain after the relay socket closes, until its own
        # event 97/11 termination. Enrollment itself must be in the socket life.
        tracks = [r for r in by[120] if r[6] == server and r[7] == app
                  and link[3] <= r[3] <= finish]
        track = _one(tracks)
        if track:
            competing = []
            for other in links:
                if other is link or other[7:9] != link[7:9] or other[3] > track[3]:
                    continue
                closes = [r[3] for r in by[119] if r[5] == other[5] and r[8] == other[6]
                          and r[3] >= other[3]]
                if not closes or min(closes) >= track[3]:
                    competing.append(other)
            if competing:
                track = None
        formats = [r for r in by[121] if r[5] == speaker and r[3] <= finish]
        fmt = _one(formats)
        if track and fmt:
            hz, channels, bits = fmt[6:9]
            frame = channels * (bits // 8)
            if not hz or not frame or track[8] != ((hz << 32) | frame):
                track = None
        else:
            hz = frame = None
        input_rows = [r for r in by[135] if r[5] == connection and link[3] <= r[3] <= finish]
        drop_rows = [r for r in by[136] if r[5] == connection and r[8] == speaker and link[3] <= r[3] <= finish]
        pairs = _counter_pairs(input_rows, drop_rows)
        # An unmatched/inconsistent final snapshot must not inherit proof
        # from an earlier pair; valid earlier intervals are still retained.
        incoming, losses = _newest(input_rows), _newest(drop_rows)
        final_pair = bool(pairs and pairs[-1] == (incoming, losses))
        if pairs:
            incoming, losses = pairs[-1]
        relay_joined = bool(server and app and track and fmt and pairs
                            and (close or not closed)
                            and len([r for r in links if r[5] == connection]) == 1)
        track_ends = [r[3] for r in by[97] if track and r[5] == track[5]
                      and r[6] == 11 and r[3] >= track[3]]
        track_end = min(track_ends) if track_ends else finish
        probe_rows = [r for r in by[97] if track and r[5] == track[5]
                      and track[3] <= r[3] <= track_end]
        writer_enrollments = [r for r in by[112] if r[5] == speaker and r[3] <= finish
                              and all(r[6:9])]
        writer = _newest([r for r in writer_enrollments if r[3] <= link[3]])
        if not writer:
            writer = _newest(writer_enrollments)
        # A handoff means a single writer cannot represent the entire socket.
        writer_keys = {tuple(r[6:9]) for r in writer_enrollments
                       if r[3] >= link[3] or r is writer}
        if len(writer_keys) != 1:
            writer = None
        pcm_totals = [r for r in by[101] if r[5] == speaker and r[3] <= finish]
        writer_pcm = _newest([r for r in pcm_totals if writer and r[3] >= writer[3]])
        alias_rows = [r for r in by[111] if writer and r[5] == writer[6] and
                      r[6] == writer[7] and r[8] == writer[8] and r[3] <= finish]
        host_aliases = {r[7] for r in alias_rows if r[7]}
        opened = _one([r for r in by[100] if r[5] == speaker and r[8] == 1])
        owner_ok = bool(opened and writer and opened[3] <= writer[3] and
                        opened[6:8] == [writer[6], writer[8]])
        if not owner_ok:
            host_aliases = set()
        # Connection counters and speaker totals have different lifetimes.
        # Only use an actual later speaker snapshot to bound socket supply.
        supplied = bool(owner_ok and writer_pcm and incoming and
                        writer_pcm[3] >= link[3] and writer_pcm[7] > 0 and
                        (writer_pcm[3] < incoming[3] or writer_pcm[7] >= incoming[6]))
        start = max(link[3], writer[3]) if writer else link[3]
        queue = _writer_queue_observations(by, speaker, writer, host_aliases,
                                           start, finish, probe_rows, origin)
        priority = _newest([r for r in by[125] if r[5] in host_aliases
                            and link[3] <= r[3] <= finish])
        speaker_loss = _newest([r for r in by[129] if r[5] == speaker and r[3] <= finish])
        # Examine every retained consistent counter interval, with no double
        # counting of cumulative bytes. Keep only observed changes as incidents.
        prev = None
        healthy_relay = None
        for a, b in pairs:
            last = prev[1] if prev else None
            base = last[6:8] if last else (0, 0)
            delta = (b[6]-base[0], b[7]-base[1])
            if min(delta) >= 0 and any(delta):
                incidents.append({"connection": connection, "speaker": speaker,
                                  "start_s": _time_s(last[3] if last else link[3], origin),
                                  "end_s": _time_s(b[3], origin),
                                  "backlog_drop_bytes": delta[0], "disconnect_drop_bytes": delta[1],
                                  "classification": "observed" if relay_joined else "unresolved",
                                  "first_observable_stage": "speaker relay backlog/disconnect",
                                  "reference_loss_free_interval": healthy_relay,
                                  "missing": ["precise loss time and upstream cause"]})
            elif delta == (0, 0):
                healthy_relay = {"start_s": _time_s(last[3] if last else link[3], origin),
                                 "end_s": _time_s(b[3], origin), "discarded_bytes": 0}
            prev = (a, b)
        if relay_joined:
            healthy_queue = [i for i in queue["writer_queue_intervals"]
                             if not i["overlapping_exact_reprime_events"]]
            reference = min(healthy_queue, key=lambda i: i["queued_ms"]) if healthy_queue else None
            for interval in queue["writer_queue_intervals"]:
                if interval["overlapping_exact_reprime_events"]:
                    incidents.append({"connection": connection, "speaker": speaker,
                                      "writer": writer[7], "classification": "observed",
                                      "first_observable_stage": "verified writer runnable delay overlapping re-prime",
                                      **interval, "reference_queue_interval": reference,
                                      "missing": ["sub-sample ordering and upstream HAL timing"]})
            for r in probe_rows:
                if r[6] in (5, 7, 10):
                    incidents.append({"connection": connection, "speaker": speaker,
                                      "track": track[5], "start_s": _time_s(r[3], origin),
                                      "end_s": _time_s(r[3], origin),
                                      "classification": "observed",
                                      "first_observable_stage": {5:"Android underrun", 7:"Android skipped PCM",
                                                                 10:"Android re-prime"}[r[6]],
                                      "event_values": r[7:9],
                                      "missing": ["ordering of earlier writer/relay supply and opaque HAL"]})
        prime = _newest([r for r in probe_rows if r[6] == 14])
        counters = _newest([r for r in probe_rows if r[6] == 2])
        playback = bool(prime and counters and counters[7] >= 0 and counters[8] >= 0)
        # Android consumes skipped PCM separately. Bound every cumulative
        # observation by a later relay snapshot or the closed socket total
        # (119 includes one 16-byte format header). Allow drain after close.
        ceiling = max(0, close[6] - 16) if close else None
        if ceiling is not None and incoming and incoming[7] > ceiling:
            playback = False
        consumed = {2: 0, 3: 0}
        for row in sorted(probe_rows, key=lambda r: (r[3], r[1])):
            kind = row[6]
            if kind not in consumed:
                continue
            if row[7] < consumed[kind]:
                playback = False
            consumed[kind] = row[7]
            total = sum(consumed.values())
            if ((ceiling is not None and total > ceiling) or
                    (incoming and row[3] <= incoming[3] and total > incoming[7])):
                playback = False
        head = _newest([r for r in by[110] if track and r[5] == track[5]
                        and r[6] == 1 and track[3] <= r[3] <= track_end])
        unique = bool(relay_joined and supplied and playback and final_pair)
        if not unique:
            ambiguous.append(connection)
        sent = incoming[7] if incoming else None
        received = incoming[6] if incoming else None
        backlog = losses[6] if losses else None
        disconnected = losses[7] if losses else None
        pending = incoming[8] if incoming else None
        conservation = (received - sent - backlog - disconnected - pending
                        if None not in (received, sent, backlog, disconnected, pending) else None)
        paired.append({
            "connection": connection, "speaker": speaker, "track": track[5] if track else None,
            "incomplete_counter_tail": bool(pairs and not final_pair),
            "identities_joined": unique, "relay_joined": relay_joined, "closed": close is not None,
            "duration_s": round((close[3] - link[3]) / SECONDS, 3) if close else None,
            "hz": hz, "bytes_per_frame": frame,
            "received_bytes": received, "forwarded_pcm_bytes": sent,
            "backlog_drop_bytes": backlog, "disconnect_drop_bytes": disconnected,
            "pending_pcm_bytes": pending, "unaccounted_bytes_at_last_counters": conservation,
            "socket_pcm_limit_bytes": ceiling,
            "playback_head_frames": head[7] if head else None,
            "playback_head_at_s": _time_s(head[3], origin) if head else None,
            "android_received_bytes": counters[7] if counters else None,
            "android_written_bytes_including_padding": counters[8] if counters else None,
            "android_skipped_bytes": (_newest([r for r in probe_rows if r[6] == 3]) or [None]*9)[7],
            "android_reprimes": prime[7] if prime else None,
            "android_underrun_count": prime[8] if prime else None,
            "writer_enrollment_identity": writer[7] if writer else None,
            "writer_accepted_bytes_cumulative": writer_pcm[7] if writer_pcm else None,
            **queue,
            "writer_effective_nice": (
                priority[6] - (1 << 64) if priority and priority[6] >= (1 << 63)
                else priority[6] if priority else None),
            "speaker_no_client_drop_bytes_cumulative": speaker_loss[6] if speaker_loss else None,
            "relay_discard_verified_bytes": (backlog + disconnected
                                            if relay_joined and backlog is not None and disconnected is not None else None),
            "missing": (["unique Android peer/track lifecycle"] if not track else []) +
                       (["paired, conserved per-connection input/send/drop snapshots"] if not final_pair else []) +
                       (["consistent Android playback/underrun counters"] if not playback else []) +
                       (["speaker open matching writer process and image"] if not owner_ok else []) +
                       (["consistent writer supply counters"] if not supplied else []) +
                       (["socket close record"] if close is None else []) +
                       (["speaker-matched PCM writer enrollment"] if writer is None else []) +
                       (["two exact-writer, success-poll-verified scheduler samples"]
                        if not queue["verified_queue_intervals"] else []),
        })
    retained_writer = len(by[101])
    # The guest reports a time-constraint request, not a Linux RT transition.
    # A Mach target port is NOT an independently verified PCM-writer TID.
    policy_requests = [{
        "at_s": _time_s(r[3], origin), "audio_process": r[5],
        "mach_thread_port": r[6], "flavor": r[7],
        "mach_ack_status": r[8] & 0xffffffff,
        "thread_target_found": bool(r[8] >> 32),
        "verified_pcm_writer_target": False,
        "actual_linux_policy_from_writer_sample_only": True,
    } for r in by[137]]
    return {
        "classification": "unresolved",
        "underlying_root_cause": "unresolved",
        "unobservable_boundary": "earliest pre-write iOS CoreAudio callback timing",
        "usable_interval_seconds": None,
        "unit": "bytes, PCM frames and events",
        "denominator": "observed recorder interval and each connection lifetime",
        "writer_pcm_records": retained_writer, "audio_time_constraint_requests": policy_requests,
        "connection_count": len(links), "joined_connections": sum(p["identities_joined"] for p in paired),
        "connections": paired, "truncated_connections": 0,
        "relay_joined_connections": sum(p["relay_joined"] for p in paired),
        "no_client_incidents": no_client, "incidents": incidents,
        "unmatched_connection_ids": ambiguous,
        "first_late_stage": "unresolved: observed guest writer vs relay vs Android playback requires joined interval analysis",
        "proven_mechanism": "Android reprime and PCM silence can follow starvation, not necessarily the earliest scheduling fault",
        "alternatives": ["upstream callback/mixer supply", "guest writer runnable delay",
                         "socket bridge drop", "Android track scheduling"],
        "missing_evidence": (["no unique speaker-to-track lifetimes"] if not paired or ambiguous else []) +
                            ["pre-write iOS CoreAudio callback timing unobservable without separate HAL build"],
        "coverage": coverage,
    }


def _graphics(by, coverage, origin, phases):
    host_process = defaultdict(set)
    display_peer = defaultdict(set)
    for r in by[60]:
        if r[5] and r[6]:
            host_process[r[5]].add(r[6])
    for r in by[85]:
        if r[5] and r[7]:
            display_peer[r[5]].add(r[7])
    windows = [(attempt, end, next_open) for attempt, _, _, end, next_open in phases
               if end is not None]
    def marked_attempt(when):
        return next((attempt for attempt, start, end in windows
                     if start <= when and (end is None or when <= end)), None)
    swap_owners = defaultdict(set)
    for r in by[131]:
        if r[7] >> 32 == 1:
            swap_owners[r[7] & 0xffffffff].add((r[5], r[6], r[3]))
    guest = defaultdict(list)
    for row in by[131]:
        guest[row[6]].append(row)
    calls_by_swap = _index(by[75], lambda r: (r[5], r[6]))
    maps_by_swap = _index(by[76], lambda r: (r[5], r[6]))
    sends_by_sequence = _index(by[69], lambda r: (r[5], r[6]))
    receives_by_sequence = _index(by[80], lambda r: r[6])
    applies_by_sequence = _index(by[81], lambda r: (r[5], r[6]))
    spans_by_swap = _index(by[132], lambda r: r[6])
    result = []
    for token, rows in sorted(guest.items()):
        first = _one([r for r in rows if (r[7] >> 32) == 1])
        if first is None:
            result.append({"swap_key": token, "joined": False, "missing": ["unique SwapEnd entry"]})
            continue
        owner, swap, begin = first[5], first[7] & 0xffffffff, first[3]
        stages = {(r[7] >> 32) for r in rows}
        enqueue = _one([r for r in rows if r[7] >> 32 == 3])
        dequeue = _one([r for r in rows if r[7] >> 32 == 4])
        worker = _one([r for r in rows if (r[7] >> 32) == 6])
        attempt = marked_attempt(begin)
        image = _newest([r for r in by[41] if r[5] == owner and r[3] <= begin])
        host_calls = [r for r in calls_by_swap[owner, swap]
                      if begin <= r[3] <= begin + 5 * SECONDS]
        host_id_rows = {r[8] for r in host_calls if r[8]}
        hostid = next(iter(host_id_rows)) if len(host_id_rows) == 1 else None
        host_phases = {r[7] >> 32 for r in host_calls}
        calls = []
        for entry_phase, return_phase in ((1, 2), (3, 4)):
            entries = [r for r in host_calls if r[7] >> 32 == entry_phase]
            returns = [r for r in host_calls if r[7] >> 32 == return_phase]
            e, r = _one(entries), _one(returns)
            if entries or returns:
                calls.append((e, r))
        host_completed = bool(calls and all(e and r and e[3] <= r[3]
                              for e, r in calls) and
                              all(calls[i][1][3] <= calls[i+1][0][3]
                                  for i in range(len(calls)-1)))
        host_entry = calls[0][0] if host_completed else None
        maps = [r for r in maps_by_swap[hostid, swap]
                if hostid is not None and begin <= r[3] <= begin + 10 * SECONDS]
        mapping = _one(maps)
        sent = _one([r for r in sends_by_sequence[hostid, mapping[7]]
                     if r[7] == 1 and abs(r[3] - mapping[3]) <= 10 * MS]) if mapping else None
        gen_candidates = {gen for gen, peers in display_peer.items()
                          if hostid is not None and len(peers) == 1 and host_process[hostid] == peers}
        receives = [r for r in receives_by_sequence[mapping[7]] if r[5] in gen_candidates] if mapping else []
        recv = _one(receives)
        apply = _one([r for r in applies_by_sequence[recv[5], recv[6]]
                      if r[3] >= recv[3]]) if recv else None
        sure = bool(mapping and mapping[8] & 1 and mapping[8] >> 32)
        spans = spans_by_swap[token]
        # A swap can wait on several fences. Sum each kind separately.
        # Worker span 5 encloses the other spans and must never be added to them.
        gaps = Counter()
        missing = []
        for span in spans:
            if not begin <= span[3] <= span[4] or (worker and span[4] > worker[3]):
                missing.append("guest span outside swap lifetime")
                continue
            gaps[str(span[7] >> 32)] += span[4] - span[3]
        gaps = {k: round(v / MS, 3) for k, v in gaps.items()}
        if not enqueue: missing.append("unique SwapEnd enqueue disposition")
        if not dequeue: missing.append("unique worker dequeue")
        if not worker: missing.append("unique worker outcome")
        if 8 in stages or 9 in stages:
            missing.append("synchronous fallback/coalesced swap is not a delivered frame chain")
        if any(r[5] != owner or (r[7] & 0xffffffff) != swap for r in rows + spans):
            missing.append("conflicting guest swap identity")
        if sum(abs(t - begin) <= 10 * SECONDS for _, _, t in swap_owners[swap]) != 1:
            missing.append("ambiguous reused swap ID across guest owners/generations")
        if enqueue and dequeue and worker and not begin <= enqueue[3] <= dequeue[3] <= worker[3]:
            missing.append("guest stages out of order")
        if not hostid or any(r[8] != hostid for r in host_calls):
            missing.append("unique GPU-host client identity")
        if host_entry and not _one([r for r in by[60] if r[5] == hostid and r[6]
                                    and r[3] <= host_entry[3]]):
            missing.append("GPU host enrollment before call")
        if recv and not _one([r for r in by[85] if r[5] == recv[5] and r[7]
                              and r[3] <= recv[3]]):
            missing.append("display peer enrollment before receipt")
        if not host_completed: missing.append("matched GPU host call entry and result")
        if host_completed and worker and calls[-1][1][3] > worker[3]:
            missing.append("worker outcome precedes GPU return")
        if host_entry and dequeue and host_entry[3] < dequeue[3]:
            missing.append("GPU call precedes worker dequeue")
        if host_entry and mapping and mapping[3] < host_entry[3]:
            missing.append("packet mapping precedes GPU call")
        if mapping is None: missing.append("GPU host swap-to-display-sequence mapping")
        if not sure: missing.append("confirmed mapping to actual displayed swap (not merely nearby frame)")
        if not sent: missing.append("host frame send confirmation")
        if not recv: missing.append("matching Android frame receipt")
        if sent and recv and recv[3] < sent[3]:
            missing.append("Android receipt precedes host send")
        if not apply: missing.append("matching Android apply")
        result.append({
            "swap_key": token, "swap_id": swap, "guest_owner": owner,
            "gpu_host_id": hostid, "display_sequence": mapping[7] if mapping else None,
            "android_generation": recv[5] if recv else None,
            "post_playable": bool(attempt) if windows else None,
            "attempt": attempt, "guest_image": image[6] if image else None,
            "guest_role": ROLES.get(image[7], "unknown") if image else "unknown",
            "active_game_scene_verified": False,
            "scene_activity": "unknown; owner-marked post-Playable window only",
            "swap_at_s": _time_s(begin, origin),
            "stages_seen": sorted(stages),
            "gpu_host_call_phases": sorted(host_phases),
            "queue_delay_ms": _round_ns(_one([r for r in rows if (r[7] >> 32) == 3])[3],
                                        _one([r for r in rows if (r[7] >> 32) == 4])[3])
                                   if 3 in stages and 4 in stages and
                                   len([r for r in rows if (r[7] >> 32) == 3]) == 1 and
                                   len([r for r in rows if (r[7] >> 32) == 4]) == 1 else None,
            "named_wait_spans_ms": gaps,
            "host_round_trip_ms": _round_ns(min(r[3] for r in host_calls), max(r[3] for r in host_calls))
                                 if len(host_calls) >= 2 else None,
            "android_receive_to_apply_ms": _round_ns(recv[3], apply[3]) if recv and apply else None,
            "host_to_android_receive_ms": _round_ns(mapping[3], recv[3]) if mapping and recv else None,
            "total_swapend_to_android_apply_ms": _round_ns(begin, apply[3]) if apply else None,
            "joined": bool(not missing),
            "missing": missing,
        })
    # v0.3.22: instrument the caller within guest WebKit/Frenzy, rather
    # than assuming that the system board's compositor frames are game frames.
    def guest_gpu_identity(row):
        image = _newest([i for i in by[41] if i[5] == row[5] and i[3] <= row[3]])
        role = image[7] if image else 0
        return {
            "guest_process": row[5],
            "guest_image": image[6] if image else None,
            "guest_role": ROLES.get(role, "unknown"),
            "is_selected_game_or_webkit": role in (1, 5),
        }
    guest_gpu_slow = []
    for r in by[138]:
        identity = guest_gpu_identity(r)
        guest_gpu_slow.append({
            **identity,
            "at_s": _time_s(r[3], origin),
            "duration_ms": _round_ns(r[3], r[4]),
            "gpu_method_selector": r[6],
            "guest_thread_alias": r[7],
            "method_result": r[8],
            "actual_game_frame_stall_verified": False,
        })
    guest_gpu_activity = []
    for r in by[139]:
        identity = guest_gpu_identity(r)
        guest_gpu_activity.append({
            **identity,
            "start_s": _time_s(r[3], origin),
            "end_s": _time_s(r[4], origin),
            "method_selector": r[6],
            "count": r[7],
            "sum_host_method_wall_ms": round(r[8] / MS, 3),
            "partial_second_or_sampling_limited": True,
            "actual_game_frame_cadence_verified": False,
        })
    # Host method spans have a verified SO_PEERCRED guest process identity, but
    # no proof that a particular JavaScript frame awaited the method. Preserve
    # that boundary instead of promoting coincident GPU waits to root cause.
    control_stalls = []
    for r in by[77]:
        if not (r[5] and r[4] >= r[3]):
            continue
        owner = _newest([i for i in by[41] if i[5] == r[5] and i[3] <= r[3]])
        control_stalls.append({
            "at_s": _time_s(r[3], origin),
            "duration_ms": _round_ns(r[3], r[4]),
            "guest_process": r[5],
            "guest_role": ROLES.get(owner[7], "unknown") if owner else "unknown",
            "selector": r[6], "gpu_client": r[7], "result": r[8],
            "post_playable_attempt": marked_attempt(r[3]),
            "blocked_guest_frame_producer_verified": False,
        })
    samples = [r for r in result if r.get("post_playable") is True]
    complete = sum(r.get("joined", False) for r in result)
    return {
        "classification": "unresolved",
        "underlying_root_cause": "unresolved",
        "unobservable_boundary": "Tiny You scene content/cadence inside guest display surface",
        "unit": "sampled swaps and milliseconds", "denominator": "sampled guest SwapEnds",
        "sampled_swap_count": len(guest), "fully_joined_swap_count": complete,
        "post_playable_sampled_swaps": len(samples) if windows else None,
        "swaps": result, "truncated_swaps": 0,
        "slow_gpu_method_spans": control_stalls,
        "guest_webkit_app_gpu_slow_calls": guest_gpu_slow,
        "guest_webkit_app_gpu_activity": guest_gpu_activity,
        "guest_webkit_activity_present": any(
            r["is_selected_game_or_webkit"] for r in guest_gpu_activity),
        "guest_gpu_call_coverage": (
            "Guest process GPU method timing and sampled per-thread selector activity. "
            "Shared GPU command rings, async completion and private WebKit JavaScript "
            "frame production remain unobserved."),

        "active_scene_content_fps_verified": False,
        "first_late_stage": "unresolved unless a delayed joined swap is contrasted with a healthy same-scene swap",
        "alternatives": ["guest never produced SwapEnd", "coalesced earlier swap",
                         "GPU event wait", "host present/scanout", "Android apply delay"],
        "missing_evidence": (["manual playable marker"] if not windows else []) +
                            (["no full guest-to-Android swap identity join retained"]
                             if not complete else []) +
                            ["distinct game scene content cadence unverified by frame delivery"],
        "coverage": coverage,
    }


def _loading(by, coverage, origin, records):
    transactions = []
    # Match to raw monotonic event time, never display-rounded milliseconds.
    phases = list(capture_phases(records)) if records else []
    windows = [(start, end) for _, _, start, end, _ in phases
               if start is not None and end is not None]
    by_key = defaultdict(list)
    for row in by[133]:
        by_key[row[6]].append(row)
    intents = _index(by[123], lambda r: (r[6], r[8]))
    terminals = _index(by[124], lambda r: r[5])
    edges = _index(by[107], lambda r: r[6])
    waits_by_reply = _index(by[134], lambda r: r[6])
    for key, rows in sorted(by_key.items()):
        req = [r for r in rows if (r[8] >> 32) == 1]
        recv_service = [r for r in rows if (r[8] >> 32) == 4]
        replies = [r for r in rows if (r[8] >> 32) == 2]
        client = [r for r in rows if (r[8] >> 32) == 3]
        entry, service, response, taken = map(_one, (req, recv_service, replies, client))
        reasons = []
        if any(len(group) != 1 for group in (req, recv_service, replies, client)):
            reasons.append("ambiguous/reused reply port or missing stage")
        if entry and service and response and taken and (
                not all((entry[5], service[5], taken[7], entry[7], key, response[7]))):
            reasons.append("missing nonzero process/thread/port identity")
        if entry and service and (entry[7] != service[7] or (entry[8] & 0xffffffff) !=
                                  (service[8] & 0xffffffff) or service[3] < entry[3]):
            reasons.append("provider request does not match original destination and message ID")
        if service and response and (response[5] != service[5] or response[3] < service[3]):
            reasons.append("response sender differs from observed provider or predates its receive")
        if entry and response and response[7] != entry[5]:
            reasons.append("reply recipient differs from requester")
        if entry and taken and (entry[5] != taken[5]):
            reasons.append("reply consumer differs from requester")
        if response and taken and (response[8] & 0xffffffff) != (taken[8] & 0xffffffff):
            reasons.append("received reply ID differs from enqueued reply")
        if response and taken and (taken[3] < response[3]):
            reasons.append("client received before reply was enqueued")
        waits = [r for r in waits_by_reply[key] if taken and
                 r[5] == taken[5] and r[7] == taken[7] and r[8] == 1
                 and entry and response and entry[3] <= r[3] <= response[3] <= r[4] <= taken[3]
                 and r[4] - r[3] >= 20 * MS]
        wait = _one(waits)
        if not wait:
            reasons.append("no matching >=20-ms wait span with receiving thread")
        complete = not reasons
        # A compiler receive emits 133/4 before 107/2 and 124 under the
        # IPC lock. Bind the same token, source, destination and exec image.
        # Never treat a generic wait as proof of compiler execution.
        image = _newest([r for r in by[41] if service and r[5] == service[5]
                         and r[3] <= service[3]])
        compiler_token = None
        if complete and image and image[7] == 7:
            candidates = [r for r in intents[service[5], entry[7]]
                          if entry[3] <= r[3] <= service[3]]
            intent = _one(candidates)
            if intent and intent[5] and intent[7] == image[6]:
                token = intent[5]
                terminal = _one(terminals[token])
                start_edge = _one([r for r in edges[token] if r[8] == 1])
                end_edge = _one([r for r in edges[token] if r[8] != 1])
                if (terminal and terminal[6:9] == intent[6:9] and start_edge and end_edge
                        and start_edge[5] == entry[5] and end_edge[5] == service[5]
                        and end_edge[8] == 2 and entry[3] <= start_edge[3] <= intent[3]
                        and service[3] <= end_edge[3] <= terminal[3] <= response[3]):
                    compiler_token = token
            if compiler_token is None:
                reasons.append("compiler request/receive token missing, ambiguous or discarded")
        transactions.append({
            "compiler_message_token": compiler_token,
            "reply_port_generation": key,
            "request_at_s": round((entry[3]-origin)/SECONDS, 3) if entry else None,
            "client_received_at_s": round((taken[3]-origin)/SECONDS, 3) if taken else None,
            "requester": entry[5] if entry else None,
            "service": service[5] if service else None,
            "request_message_id": entry[8] & 0xffffffff if entry else None,
            "destination_port_generation": entry[7] if entry else None,
            "receiving_thread": taken[7] if taken else None,
            "wait_start_s": _time_s(wait[3], origin) if wait else None,
            "wait_end_s": _time_s(wait[4], origin) if wait else None,
            "response_message_id": response[8] & 0xffffffff if response else None,
            "service_role": next((ROLES.get(x[7], "unknown") for x in reversed(by[41])
                                  if service and x[5] == service[5] and x[3] <= service[3]),
                                 "unknown"),
            "request_to_service_ms": _round_ns(entry[3], service[3]) if entry and service else None,
            "service_to_reply_ms": _round_ns(service[3], response[3]) if service and response else None,
            "reply_to_client_ms": _round_ns(response[3], taken[3]) if response and taken else None,
            "selected_thread_wait_ms": _round_ns(wait[3], wait[4]) if wait else None,
            "complete_observed_ipc_chain": complete,
            "request_inside_manual_loading_window": bool(entry and
                any(start <= entry[3] <= end for start, end in windows)),
            "within_manual_loading_window": bool(
                complete and entry and taken and
                any(start <= entry[3] <= taken[3] <= end for start, end in windows)),
            "proved_playable_dependency": False,
            "internal_operation": "unobserved; matched service IPC is not internal compiler/cache/network timing",
            "missing": reasons,
        })
    loads = [{"attempt": attempt,
              "opening_s": round((start-origin)/SECONDS, 3) if start else None,
              "playable_s": round((end-origin)/SECONDS, 3) if end else None,
              "load_to_playable_s": round((end-start)/SECONDS, 3) if start and end else None,
              "valid_markers": bool(start and end)}
             for attempt, _, start, end, _ in phases]
    completed = sum(x["complete_observed_ipc_chain"] for x in transactions)
    return {
        "classification": "unresolved",
        "underlying_root_cause": "unresolved",
        "unobservable_boundary": "Tiny You internal playability/readiness condition",
        "unit": "milliseconds and marked seconds",
        "denominator": "selected-app request/reply generations and valid manual phase pairs",
        "loading_attempts": loads, "candidate_port_generations": len(by_key),
        "observed_complete_ipc_chains": completed,
        "transactions": transactions, "truncated_transactions": 0,
        "first_late_stage": "request/service/reply stages measured; game-internal playable readiness remains opaque",
        "alternatives": ["app asset/network I/O", "local file/cache", "JavaScript CPU",
                         "compiler execution", "uncaptured internal game readiness"],
        "missing_evidence": (["a valid opening and owner-confirmed playable marker"]
                             if not any(x["valid_markers"] for x in loads) else []) +
                            (["no unique service dequeue/reply/blocked-client chain retained"]
                             if not completed else []) +
                            ["no proven dependency from any individual IPC to game-internal playable readiness"],
        "coverage": coverage,
    }



def diagnose_observed_boundaries(result):
    """Stage-local conclusions from *complete* identity joins, not time proximity."""
    audio = result["domains"]["audio"]
    links = [p for p in audio["connections"] if p.get("relay_joined", p["identities_joined"])]
    relays = [p for p in links if (p.get("relay_discard_verified_bytes") or 0) > 0]
    starved = [p for p in links if (p.get("android_reprimes") or 0) > 0]
    queue_overlaps = [p for p in links if p.get("writer_queue_at_reprime_ms") is not None]
    if queue_overlaps:
        # A later relay loss must not hide a different, identity-confirmed
        # scheduler signal. The Linux queue interval is about 1s, so the
        # exact ordering relative to Android's re-prime is still unknown.
        worst = max(queue_overlaps, key=lambda p: p["writer_queue_at_reprime_ms"])
        audio["additional_observed_boundary"] = (
            f"Writer {worst['writer_enrollment_identity']} for speaker {worst['speaker']} "
            f"accumulated up to {worst['writer_queue_at_reprime_ms']:.3f} ms "
            "of Linux runnable-queue time in an exact-writer-verified sample "
            "interval overlapping a downstream re-prime; this is correlation "
            "only, not proof of the initial cause.")
    if audio.get("no_client_incidents"):
        audio["no_client_discard_verified_bytes"] = sum(
            x["discarded_bytes"] for x in audio["no_client_incidents"])
    if relays:
        audio["classification"] = "observed"
        total = sum(p["relay_discard_verified_bytes"] for p in relays)
        audio["first_late_stage"] = (
            f"At least {total} PCM bytes were lost at the identified speaker-relay "
            f"connection(s); this is proven downstream loss, not proof of its initial cause.")
        audio["strongest_observed_dependency"] = "specific socket connection PCM relay accept/discard/forward"
    elif audio.get("no_client_incidents"):
        audio["classification"] = "observed"
        total = sum(x["discarded_bytes"] for x in audio["no_client_incidents"])
        audio["first_late_stage"] = (
            f"At least {total} PCM bytes discarded while no Android client was connected; "
            "exact playback impact and initial cause remain unobserved.")
        audio["strongest_observed_dependency"] = "speaker relay no-client loss"
    elif starved:
        audio["classification"] = "observed"
        matched_queue = [p for p in starved if p.get("writer_queue_at_reprime_ms") is not None]
        if matched_queue:
            worst = max(matched_queue, key=lambda p: p["writer_queue_at_reprime_ms"])
            audio["first_late_stage"] = (
                f"Exact writer runnable-queue counter increased by "
                f"{worst['writer_queue_at_reprime_ms']:.3f} ms within a verified "
                f"sampling interval containing an Android re-prime "
                f"(speaker {worst['speaker']}, connection {worst['connection']}); "
                "within-interval ordering and upstream HAL delay are unobserved. "
                "Temporal overlap does not prove the cause.")
            audio["strongest_observed_dependency"] = (
                "identity-verified Linux writer runnable-queue interval overlapping re-prime")
        else:
            audio["first_late_stage"] = (
                "An identity-matched Android AudioTrack re-prime followed insufficient "
                "buffered supply; exact upstream writer scheduling at this incident "
                "and the first CoreAudio callback remain unobserved.")
            audio["strongest_observed_dependency"] = "Android track exhaustion after socket playback supply"
    elif any(i["classification"] == "observed" for i in audio.get("incidents", [])):
        audio["classification"] = "observed"
        audio["first_late_stage"] = "Identity-matched downstream audio incident; earlier supply remains unobserved."
        audio["strongest_observed_dependency"] = "observed relay / Android audio boundary"
    else:
        audio["strongest_observed_dependency"] = "no complete audio shortfall chain observed"

    graphics = result["domains"]["gameplay"]
    joined = [x for x in graphics["swaps"] if x.get("joined") and x.get("post_playable")]
    # Compare the individual measured spans in worker execution order.
    # Nested host/worker timers are alternatives, never additive costs.
    guest_spans = (("7", "guest composition event wait"),
                   ("14", "guest picture preparation"),
                   ("11", "combined wait/present/release"),
                   ("12", "guest GPU event wait"),
                   ("13", "guest present call"))
    stages = (("queue_delay_ms", "guest swap queue"),
              ("host_round_trip_ms", "GPU host request/return"),
              ("host_to_android_receive_ms", "GPU host display relay"),
              ("android_receive_to_apply_ms", "Android display apply"))
    # Assess every retained frame, including drops and incomplete traces,
    # before choosing examples. Cohorts are the same marked attempt and actual
    # producer/image/host/display generation, NOT proof of a changing scene.
    cohorts = defaultdict(list)
    for frame in joined:
        key = tuple(frame.get(k) for k in ("attempt", "guest_owner", "guest_image",
                                            "gpu_host_id", "android_generation"))
        if all(v is not None for v in key) and frame.get("total_swapend_to_android_apply_ms") is not None:
            cohorts[key].append(frame)
    references = {}
    for frames in cohorts.values():
        reference = min(frames, key=lambda x: x["total_swapend_to_android_apply_ms"])
        for frame in frames:
            references[frame["swap_key"]] = reference
    graphics["incidents"] = []
    comparisons = []
    for frame in graphics["swaps"]:
        incident = {"swap_key": frame["swap_key"], "at_s": frame.get("swap_at_s"),
                    "attempt": frame.get("attempt"), "scene_activity_verified": False,
                    "classification": "unresolved", "missing": list(frame.get("missing", []))}
        reference = references.get(frame["swap_key"])
        if 9 in frame.get("stages_seen", []) and "conflicting guest swap identity" not in incident["missing"]:
            incident.update(classification="observed", first_observable_stage="guest swap coalesced")
            incident["missing"].append("whether this dropped swap affected active Tiny You gameplay")
        elif reference:
            different = [(label, frame[name]-reference[name])
                         for name, label in stages if frame.get(name) is not None
                         and reference.get(name) is not None and frame[name] > reference[name]]
            waits = frame.get("named_wait_spans_ms", {})
            baseline = reference.get("named_wait_spans_ms", {})
            excess = [(label, waits[k] - baseline[k]) for k, label in guest_spans
                      if k in waits and k in baseline and waits[k] > baseline[k]]
            # Keep the queue first, then guest work, then delivery.
            pos = int(bool(different and different[0][0] == "guest swap queue"))
            if not excess and "5" in waits and "5" in baseline and waits["5"] > baseline["5"] and not any(
                    name == "GPU host request/return" for name, _ in different):
                excess.append(("guest display worker (inclusive)", waits["5"] - baseline["5"]))
            different[pos:pos] = excess
            unmatched = {label: waits[k] for k, label in guest_spans if k in waits and k not in baseline}
            if unmatched:
                incident["unmatched_guest_spans_ms"] = unmatched
                incident["missing"].append("matching guest spans in reference")
            if different:
                largest = max(different, key=lambda x: x[1])
                incident.update(classification="observed", first_observable_stage=different[0][0],
                                first_stage_excess_ms=round(different[0][1], 3),
                                reference_swap_key=reference["swap_key"],
                                reference_total_ms=reference["total_swapend_to_android_apply_ms"],
                                total_ms=frame["total_swapend_to_android_apply_ms"])
                comparisons.append((frame, reference, largest))
            else:
                if unmatched:
                    incident["first_observable_stage"] = next(iter(unmatched))
                    incident["observed_duration_ms"] = next(iter(unmatched.values()))
                else:
                    incident["missing"].append("no excess in comparable stages")
                incident["total_ms"] = frame["total_swapend_to_android_apply_ms"]
                incident["reference_total_ms"] = reference["total_swapend_to_android_apply_ms"]
        else:
            incident["missing"].append("no verified same-producer, same-attempt faster reference")
        incident["missing"].append("active scene/content cadence unobservable")
        graphics["incidents"].append(incident)
    if comparisons:
        slowest, fastest, largest = max(comparisons, key=lambda x:
            x[0]["total_swapend_to_android_apply_ms"] - x[1]["total_swapend_to_android_apply_ms"])
        label, delta = largest
        graphics["classification"] = "observed"
        graphics["same_window_comparison"] = {
            "worst_swap_key": slowest["swap_key"], "reference_swap_key": fastest["swap_key"],
            "worst_total_ms": slowest["total_swapend_to_android_apply_ms"],
            "reference_total_ms": fastest["total_swapend_to_android_apply_ms"],
            "largest_observed_stage_excess": label, "stage_excess_ms": round(delta, 3),
            "same_game_scene_verified": False}
        graphics["first_late_stage"] = (
            f"Largest measured relative delay in joined post-playable swaps: "
            f"{label} +{delta:.3f} ms versus a faster same-producer frame; "
            "active game scene content and FPS remain unknown.")
        graphics["strongest_observed_dependency"] = label
    if "strongest_observed_dependency" not in graphics:
        graphics["strongest_observed_dependency"] = (
            "swap-to-present-to-Android identity chain"
            if any(x.get("joined") for x in graphics["swaps"]) else "none complete")

    loading = result["domains"]["loading"]
    # Manual opening/playable markers define the comparison window.
    candidates = [t for t in loading["transactions"]
                  if t["complete_observed_ipc_chain"]
                  and t["within_manual_loading_window"]]
    loading["incidents"] = []
    fastest_by_request = {}
    for t in candidates:
        key = (t.get("requester"), t.get("service"), t.get("request_message_id"))
        prior = fastest_by_request.get(key)
        if prior is None or t["selected_thread_wait_ms"] < prior["selected_thread_wait_ms"]:
            fastest_by_request[key] = t
    for t in loading["transactions"]:
        if not t["within_manual_loading_window"]:
            if t.get("request_inside_manual_loading_window"):
                loading["incidents"].append({
                    "reply_port_generation": t["reply_port_generation"],
                    "start_s": t.get("request_at_s"), "end_s": t.get("client_received_at_s"),
                    "classification": "unresolved",
                    "first_observable_stage": "incomplete or post-Playable client reply",
                    "missing": t.get("missing", []) + ["complete chain wholly within marked loading window"]})
            continue
        key = (t.get("requester"), t.get("service"), t.get("request_message_id"))
        ref = fastest_by_request[key]
        stages = ("request_to_service_ms", "service_to_reply_ms", "reply_to_client_ms")
        delta = [(k, t[k] - ref[k]) for k in stages if t.get(k) is not None and ref.get(k) is not None
                 and t[k] > ref[k]]
        loading["incidents"].append({
            "reply_port_generation": t["reply_port_generation"],
            "start_s": t.get("wait_start_s"), "end_s": t.get("wait_end_s"),
            "classification": "observed", "wait_ms": t["selected_thread_wait_ms"],
            "first_observable_stage": delta[0][0] if delta else "matched blocked-client IPC wait",
            "first_stage_excess_ms": round(delta[0][1], 3) if delta else None,
            "reference_reply_port_generation": ref["reply_port_generation"] if ref is not t else None,
            "compiler_message_token": t.get("compiler_message_token"),
            "missing": t.get("missing", []) + ["internal provider operation and Tiny You readiness dependency unobservable"]})
    if candidates:
        loading["classification"] = "observed"
        biggest = max(candidates, key=lambda t: t["selected_thread_wait_ms"] or -1)
        loading["longest_matched_loading_wait"] = {
            "reply_port_generation": biggest["reply_port_generation"],
            "wait_ms": biggest["selected_thread_wait_ms"],
            "request_to_service_ms": biggest["request_to_service_ms"],
            "service_to_reply_ms": biggest["service_to_reply_ms"],
            "reply_to_client_ms": biggest["reply_to_client_ms"],
            "proves_game_readiness": False,
        }
        loading["strongest_observed_dependency"] = (
            "selected app/WebKit thread's identity-matched request/received reply")
        loading["first_late_stage"] = (
            f"Matched {biggest['selected_thread_wait_ms']} ms selected-app IPC wait "
            f"within the marked loading window; the application's dependency on "
            "this reply for playability remains unproved.")
    else:
        loading["strongest_observed_dependency"] = "no complete IPC wait/reply inside marked loading interval"
    return result


def _select_examples(result):
    """Full retained trace is classified first; only then cap presentation rows.

    The single boot-scoped ring and ZIP are unchanged. A late rare stall or
    discarded audio connection must survive selection even if it follows
    dozens of uneventful incidents.
    """
    audio, graphics, loading = (result["domains"][name] for name in EVENTS)

    links = audio["connections"]
    audio["connections"] = sorted(
        links, key=lambda p: (
            # Unjoined numeric loss is not enough to attribute a speaker/track;
            # prefer complete identities before ranking severity.
            bool(p.get("relay_joined", p.get("identities_joined"))),
            max(0, p.get("relay_discard_verified_bytes") or 0),
            max(0, p.get("android_reprimes") or 0),
            max(0, p.get("writer_queue_at_reprime_ms") or 0),
            max(0, p.get("max_writer_queue_ms") or 0)), reverse=True)[:32]
    audio["truncated_connections"] = max(0, len(links) - len(audio["connections"]))
    audio["unmatched_connection_ids"] = audio["unmatched_connection_ids"][:32]

    swaps = graphics["swaps"]
    examples = sorted(swaps, key=lambda p: (
        bool(p.get("joined") and p.get("post_playable")),
        p.get("total_swapend_to_android_apply_ms") or -1,
        bool(p.get("post_playable")),
        bool(p.get("joined"))), reverse=True)[:40]
    comparison = graphics.get("same_window_comparison")
    if comparison and examples:
        reference = next((p for p in swaps
                          if p.get("swap_key") == comparison["reference_swap_key"]), None)
        if reference and reference not in examples:
            examples[-1] = reference  # preserve the actual fast contrast
    graphics["swaps"] = examples
    graphics["truncated_swaps"] = max(0, len(swaps) - len(examples))

    transactions = loading["transactions"]
    loading["transactions"] = sorted(
        transactions, key=lambda p: (
            p["within_manual_loading_window"],
            p.get("selected_thread_wait_ms") or -1,
            bool(p["complete_observed_ipc_chain"])), reverse=True)[:30]
    loading["truncated_transactions"] = max(0, len(transactions) - len(loading["transactions"]))
    return result


def assess_session(session, source_metadata=""):
    header, records, coverage, invalid = session
    origin = header["origin"]
    meta = _status_metadata(source_metadata, header.get("boot"))
    if header.get("schema") != 3:
        meta["boot_join_verified"] = False
        meta["missing"].append("v0.3.20+ requires schema 3")
    if not meta["boot_join_verified"]:
        records = []  # Never diagnose an unverified/detached or wrong-boot file.
    by = _events(records)
    phases = list(capture_phases(records)) if records else []
    partitions = {str(p): {"overwritten": value.get("overwritten", 0),
                           "missing": value.get("missing", 0), "dropped": value.get("dropped", 0)}
                  for p, value in sorted(coverage.items())}
    common = {"window_start_s": round((min(r[3] for r in records)-origin)/SECONDS, 3) if records else None,
              "window_end_s": round((max(r[4] for r in records)-origin)/SECONDS, 3) if records else None}
    result = {
        "schema": f"ipa-{meta.get('build') or 'unknown'}-causal-assessment-v1",
        "recorder": {"schema": header["schema"], "boot": header.get("boot"),
                     "invalid_rows": invalid, "retention_by_partition": partitions,
                     "source": meta},
        "measurement_interval": common,
        "domains": {
            "audio": _audio(by, {p: partitions.get(p) for p in ("1", "2", "6")}, origin),
            "gameplay": _graphics(by, {p: partitions.get(p) for p in ("2", "3", "4", "6")}, origin, phases),
            "loading": _loading(by, partitions.get("2"), origin, records),
        },
        "limitations": [
            "No automatic performance-improvement claim without an independently comparable observation.",
            "Missing/dropped/overwritten records can conceal a stage even when code ran.",
            "The unchanged iOS CoreAudio plug-in is opaque before its kernel PCM write.",
            "Frenzy/Tiny You internal scene readiness is not directly observable.",
        ],
    }
    for domain in result["domains"].values():
        domain["usable_interval"] = common
        domain["comparison"] = "no controlled before/after pair in this ZIP"
    if not meta["boot_join_verified"]:
        result["limitations"].append("No diagnosis: recorder boot/source provenance unverified.")
        for domain in result["domains"].values():
            domain["missing_evidence"].insert(0, "matching active boot/source provenance")
    if invalid:
        result["limitations"].append(f"{invalid} invalid recorder rows excluded")
    if any(any(v.values()) for v in partitions.values()):
        result["limitations"].append("recorder retention loss; chains may be incomplete")
    if any(partitions.get("2", {}).values()):
        result["domains"]["loading"]["missing_evidence"].append(
            "guest partition lost/overwritten records; opening IPC coverage is not assured")
    return _select_examples(diagnose_observed_boundaries(result))


def human_assessment(result):
    source = result["recorder"]["source"]
    lines = [f"{source.get('build') or 'unknown'} causal assessment | boot {result['recorder']['boot']} | "
             f"source {source.get('source_revision') or 'unknown'}",
             f"Applied-boot identity: {'verified' if source['boot_join_verified'] else 'UNVERIFIED'}"]
    for key in EVENTS:
        item = result["domains"][key]
        lines.extend([f"{key.upper()}: {item['classification']}",
                      f"  Earliest defensible diagnosis: {item['first_late_stage']}",
                      f"  Scope: directly observed stages are not necessarily the initial cause; "
                      f"internal limit: {item['unobservable_boundary']}.",
                      f"  Next missing evidence: {'; '.join(item['missing_evidence']) or 'none at this sampled boundary'}"])
        if item.get("incidents"):
            lines.append(f"  Incident-level records: {len(item['incidents'])}; identities, timing and missing links in JSON.")
        if key == "audio" and item.get("no_client_discard_verified_bytes"):
            lines.append(f"  No-client relay loss: {item['no_client_discard_verified_bytes']} PCM bytes "
                         f"across {len(item['no_client_incidents'])} retained intervals.")
        if item.get("additional_observed_boundary"):
            lines.append(f"  Additional observation: {item['additional_observed_boundary']}")
    lines.append("Use --json or --json-out for ranked incident examples and full aggregate "
                 "coverage. The original Share logs ZIP retains the unsummarized events.")
    return "\n".join(lines)


def read_export(archive):
    names = {e.filename for e in archive.infolist()}
    entries = [x for x in ("performance-current.jsonl",) if x in names]
    if not entries:
        raise ValueError("Share logs ZIP is missing a performance recording")
    name = entries[0]  # One boot-scoped capture; never interpret a previous boot.
    records_info = archive.getinfo(name)
    if records_info.file_size > MAX_ENTRY:
        raise ValueError("performance data exceeds archive limit")
    if sum(e.filename == name for e in archive.infolist()) != 1:
        raise ValueError("duplicate performance data entry")
    with archive.open(name) as stream:
        session = read_session(stream)
    status = ""
    if "device.txt" in names:
        if sum(e.filename == "device.txt" for e in archive.infolist()) != 1:
            raise ValueError("duplicate device metadata entry")
        entry = archive.getinfo("device.txt")
        if entry.file_size > 65536:
            raise ValueError("device metadata exceeds safe limit")
        status = archive.read(entry).decode("utf-8", errors="replace")
    return session, status


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("export", type=Path)
    ap.add_argument("--json", action="store_true", help="print machine-readable assessment")
    ap.add_argument("--json-out", type=Path, help="also save machine-readable assessment")
    ap.add_argument("--detail", action="store_true", help="append the established detailed report")
    args = ap.parse_args()
    try:
        with zipfile.ZipFile(args.export) as z:
            session, status = read_export(z)
        result = assess_session(session, status)
        output = json.dumps(result, indent=2, sort_keys=True)
        if args.json_out:
            args.json_out.write_text(output + "\n", encoding="utf-8")
        print(output if args.json else human_assessment(result))
        if args.detail and not args.json and result["recorder"]["source"]["boot_join_verified"]:
            print("\n--- Detailed retained evidence ---\n" + describe(session))
    except (ValueError, OSError, KeyError, TypeError, OverflowError, zipfile.BadZipFile) as e:
        ap.exit(1, f"assessment unavailable: {e}\n")


if __name__ == "__main__":
    main()
