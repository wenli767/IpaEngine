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


def _one(rows):
    return rows[0] if len(rows) == 1 else None


def _newest(rows):
    return max(rows, key=lambda r: (r[3], r[1])) if rows else None


def _round_ns(start, end):
    return round((end - start) / MS, 3) if end >= start else None


def _status_metadata(contents, recorder_boot):
    # Device metadata travels in the same Share logs ZIP, never a second session.
    # The selected setting and JIT request alone do not establish activation.
    result = {"source_revision": None, "build": None, "idroid_pin": None,
              "recorder_boot": None, "recorder_applied": None,
              "boot_join_verified": False, "missing": []}
    if not contents:
        result["missing"].append("device.txt / build provenance unavailable")
        return result
    for line in contents.splitlines():
        line = line.strip()
        if line.startswith("Build: "):
            result["build"] = line.partition(";")[0][7:]
            if "; iDroid pin: " in line:
                result["idroid_pin"] = line.split("; iDroid pin: ", 1)[1]
        elif line.startswith("Source revision: "):
            revision = line.partition(": ")[2].strip()
            if re.fullmatch(r"[0-9a-f]{40}", revision):
                result["source_revision"] = revision
        elif line.startswith("Recorder boot: "):
            try:
                result["recorder_boot"] = int(line.split(":", 1)[1].strip())
            except ValueError:
                pass
        elif line.startswith("Recorder applied: "):
            result["recorder_applied"] = {"true": True, "false": False}.get(
                line.partition(": ")[2].strip().lower())
    result["boot_join_verified"] = bool(
        result["source_revision"] and result["recorder_boot"] and
        result["recorder_boot"] == recorder_boot and result["recorder_applied"] is True)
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
        "reprime_overlapping_queue_intervals": 0,
    }
    if writer is None or len(host_aliases) != 1:
        return result
    alias = next(iter(host_aliases))
    polls = [r for r in by[122] if r[5] == speaker and r[6] == writer[7]
             and r[7] == alias and r[8] == 0 and start <= r[3] <= finish]
    samples = [r for r in by[116] if r[5] == alias and start <= r[3] <= finish
               and any(0 <= poll[3] - r[3] <= 250 * MS for poll in polls)]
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


def _audio(by, coverage, origin):
    links = by[118]
    paired = []
    ambiguous = []
    for link in links:
        connection, speaker, server, app = link[5:9]
        closed = [r for r in by[119] if r[5] == connection and r[8] == speaker]
        close = _one(closed)
        tracks = [r for r in by[120] if r[6] == server and r[7] == app
                  and r[3] >= link[3] and (close is None or r[3] <= close[3])]
        track = _one(tracks)
        # Format can precede OR follow socket accept; it belongs to the
        # speaker lifetime rather than the Android socket lifecycle.
        formats = [r for r in by[121] if r[5] == speaker and
                   (close is None or r[3] <= close[3])]
        fmt = _newest(formats)
        if track and fmt:
            hz, channels, bits = fmt[6:9]
            frame = channels * (bits // 8)
            if track[8] != ((hz << 32) | frame):
                track = None
        else:
            hz = frame = None
        input_rows = [r for r in by[135] if r[5] == connection]
        drop_rows = [r for r in by[136] if r[5] == connection]
        incoming, losses = _newest(input_rows), _newest(drop_rows)
        unique = bool(server and app and track and fmt and incoming and losses
                      and (close or not closed) and losses[8] == speaker)
        probe_rows = [r for r in by[97] if track and r[5] == track[5]]
        # The guest writer enrollment is explicitly keyed to the same speaker.
        # Do not add cumulative guest bytes to a socket-lifetime total.
        writer_enrollments = [r for r in by[112] if r[5] == speaker]
        writer = _newest([r for r in writer_enrollments if r[3] <= link[3]])
        if not writer:
            writer = _newest(writer_enrollments)
        pcm_totals = [r for r in by[101] if r[5] == speaker]
        writer_pcm = _newest(pcm_totals)
        alias_rows = [r for r in by[111] if writer and r[5] == writer[6] and
                      r[6] == writer[7] and r[8] == writer[8]]
        host_aliases = {r[7] for r in alias_rows}
        # Bound a live socket to its own connection; a later socket must not
        # borrow scheduler evidence from an older speaker incarnation.
        if close is not None:
            finish = close[3]
        else:
            later = [r[3] for r in links if r[5] != connection
                     and r[6] == speaker and r[3] > link[3]]
            finish = min(later) if later else float("inf")
        start = max(link[3], writer[3]) if writer else link[3]
        queue = _writer_queue_observations(by, speaker, writer, host_aliases,
                                           start, finish, probe_rows, origin)
        priority = _newest([r for r in by[125] if r[5] in host_aliases
                            and link[3] <= r[3] <= finish])
        speaker_loss = _newest([r for r in by[129] if r[5] == speaker])
        prime = _newest([r for r in probe_rows if r[6] == 14])
        counters = _newest([r for r in probe_rows if r[6] == 2])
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
            "identities_joined": unique, "closed": close is not None,
            "duration_s": round((close[3] - link[3]) / SECONDS, 3) if close else None,
            "hz": hz, "bytes_per_frame": frame,
            "received_bytes": received, "forwarded_pcm_bytes": sent,
            "backlog_drop_bytes": backlog, "disconnect_drop_bytes": disconnected,
            "pending_pcm_bytes": pending, "unaccounted_bytes_at_last_counters": conservation,
            "android_received_bytes": counters[7] if counters else None,
            "android_written_bytes_including_padding": counters[8] if counters else None,
            "android_reprimes": prime[7] if prime else None,
            "android_underrun_count": prime[8] if prime else None,
            "writer_enrollment_identity": writer[7] if writer else None,
            "writer_accepted_bytes_cumulative": writer_pcm[6] if writer_pcm else None,
            **queue,
            "writer_effective_nice": (
                priority[6] - (1 << 64) if priority and priority[6] >= (1 << 63)
                else priority[6] if priority else None),
            "speaker_no_client_drop_bytes_cumulative": speaker_loss[6] if speaker_loss else None,
            "relay_discard_verified_bytes": (backlog + disconnected
                                            if backlog is not None and disconnected is not None else None),
            "missing": (["unique Android peer/track lifecycle"] if not track else []) +
                       (["per-connection input/send/drop snapshots"] if not (incoming and losses) else []) +
                       (["Android playback/underrun counters"] if not (prime and counters) else []) +
                       (["socket close record"] if close is None else []) +
                       (["speaker-matched PCM writer enrollment"] if writer is None else []) +
                       (["two exact-writer, success-poll-verified scheduler samples"]
                        if not queue["verified_queue_intervals"] else []),
        })
    retained_writer = len(by[101])
    return {
        "classification": "unresolved",
        "underlying_root_cause": "unresolved",
        "unobservable_boundary": "earliest pre-write iOS CoreAudio callback timing",
        "usable_interval_seconds": None,
        "unit": "bytes, PCM frames and events",
        "denominator": "observed recorder interval and each connection lifetime",
        "writer_pcm_records": retained_writer,
        "connection_count": len(links), "joined_connections": sum(p["identities_joined"] for p in paired),
        "connections": paired, "truncated_connections": 0,
        "unmatched_connection_ids": ambiguous,
        "first_late_stage": "unresolved: observed guest writer vs relay vs Android playback requires joined interval analysis",
        "proven_mechanism": "Android reprime and PCM silence can follow starvation, not necessarily the earliest scheduling fault",
        "alternatives": ["upstream callback/mixer supply", "guest writer runnable delay",
                         "socket bridge drop", "Android track scheduling"],
        "missing_evidence": (["no unique speaker-to-track lifetimes"] if not paired or ambiguous else []) +
                            ["pre-write iOS CoreAudio callback timing unobservable without separate HAL build"],
        "coverage": coverage,
    }


def _graphics(by, coverage, origin, playable):
    host_process = {r[5]: r[6] for r in by[60] if r[5] and r[6]}
    display_peer = {r[5]: r[7] for r in by[85] if r[5] and r[7]}
    guest = defaultdict(list)
    for row in by[131]:
        guest[row[6]].append(row)
    result = []
    for token, rows in sorted(guest.items()):
        first = _one([r for r in rows if (r[7] >> 32) == 1])
        if first is None:
            result.append({"swap_key": token, "joined": False, "missing": ["unique SwapEnd entry"]})
            continue
        owner, swap, begin = first[5], first[7] & 0xffffffff, first[3]
        stages = {(r[7] >> 32) for r in rows}
        worker = _one([r for r in rows if (r[7] >> 32) == 6])
        host_calls = [r for r in by[75] if r[5] == owner and r[6] == swap
                      and begin <= r[3] <= begin + 5 * SECONDS]
        host_id_rows = {r[8] for r in host_calls if r[8]}
        hostid = next(iter(host_id_rows)) if len(host_id_rows) == 1 else None
        host_phases = {r[7] >> 32 for r in host_calls}
        host_completed = bool((1 in host_phases and 2 in host_phases) or
                              (3 in host_phases and 4 in host_phases))
        maps = [r for r in by[76] if hostid is not None and r[5] == hostid and
                r[6] == swap and begin <= r[3] <= begin + 10 * SECONDS]
        mapping = _one(maps)
        sent = _one([r for r in by[69] if mapping and r[5] == hostid and
                     r[6] == mapping[7] and r[7] == 1 and
                     abs(r[3] - mapping[3]) <= 10 * MS])
        gen_candidates = {gen for gen, peer in display_peer.items()
                          if hostid is not None and host_process.get(hostid) == peer}
        receives = [r for r in by[80] if mapping and r[5] in gen_candidates and r[6] == mapping[7]]
        recv = _one(receives)
        apply = _one([r for r in by[81] if recv and r[5] == recv[5] and r[6] == recv[6]
                      and r[3] >= recv[3]])
        sure = bool(mapping and mapping[8] & 1 and mapping[8] >> 32)
        spans = [r for r in by[132] if r[6] == token]
        waits = [r for r in spans if (r[7] >> 32) in (7, 11, 12, 13, 14)]
        gaps = {str(r[7] >> 32): _round_ns(r[3], r[4]) for r in spans}
        missing = []
        if 3 not in stages: missing.append("SwapEnd enqueue disposition")
        if 4 not in stages and 8 not in stages and 9 not in stages: missing.append("worker dequeue or drop")
        if not worker and 8 not in stages and 9 not in stages: missing.append("worker outcome")
        if hostid is None: missing.append("unique GPU-host client identity")
        if not host_completed: missing.append("matched GPU host call entry and result")
        if mapping is None: missing.append("GPU host swap-to-display-sequence mapping")
        if not sure: missing.append("confirmed mapping to actual displayed swap (not merely nearby frame)")
        if not sent: missing.append("host frame send confirmation")
        if not recv: missing.append("matching Android frame receipt")
        if not apply: missing.append("matching Android apply")
        result.append({
            "swap_key": token, "swap_id": swap, "guest_owner": owner,
            "gpu_host_id": hostid, "display_sequence": mapping[7] if mapping else None,
            "android_generation": recv[5] if recv else None,
            "post_playable": begin >= playable if playable else None,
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
    samples = [r for r in result if r.get("post_playable") is True]
    complete = sum(r.get("joined", False) for r in result)
    return {
        "classification": "unresolved",
        "underlying_root_cause": "unresolved",
        "unobservable_boundary": "Tiny You scene content/cadence inside guest display surface",
        "unit": "sampled swaps and milliseconds", "denominator": "sampled guest SwapEnds",
        "sampled_swap_count": len(guest), "fully_joined_swap_count": complete,
        "post_playable_sampled_swaps": len(samples) if playable else None,
        "swaps": result, "truncated_swaps": 0,
        "active_scene_content_fps_verified": False,
        "first_late_stage": "unresolved unless a delayed joined swap is contrasted with a healthy same-scene swap",
        "alternatives": ["guest never produced SwapEnd", "coalesced earlier swap",
                         "GPU event wait", "host present/scanout", "Android apply delay"],
        "missing_evidence": (["playable/active scene marker"] if not playable else []) +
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
    for key, rows in sorted(by_key.items()):
        req = [r for r in rows if (r[8] >> 32) == 1]
        recv_service = [r for r in rows if (r[8] >> 32) == 4]
        replies = [r for r in rows if (r[8] >> 32) == 2]
        client = [r for r in rows if (r[8] >> 32) == 3]
        entry, service, response, taken = map(_one, (req, recv_service, replies, client))
        reasons = []
        if any(len(group) != 1 for group in (req, recv_service, replies, client)):
            reasons.append("ambiguous/reused reply port or missing stage")
        if entry and service and (entry[7] != service[7] or (entry[8] & 0xffffffff) !=
                                  (service[8] & 0xffffffff) or service[3] < entry[3]):
            reasons.append("provider request does not match original destination and message ID")
        if service and response and (response[5] != service[5] or response[3] < service[3]):
            reasons.append("response sender differs from observed provider or predates its receive")
        if entry and taken and (entry[5] != taken[5]):
            reasons.append("reply consumer differs from requester")
        if response and taken and (response[8] & 0xffffffff) != (taken[8] & 0xffffffff):
            reasons.append("received reply ID differs from enqueued reply")
        if response and taken and (taken[3] < response[3]):
            reasons.append("client received before reply was enqueued")
        waits = [r for r in by[134] if r[6] == key and taken and
                 r[7] == taken[7] and r[3] <= taken[3] and
                 r[4] >= (entry[3] if entry else 0) and r[4] <= taken[3] + 10 * MS]
        wait = _newest(waits)
        if not wait:
            reasons.append("no matching >=20-ms wait span with receiving thread")
        complete = not reasons
        transactions.append({
            "reply_port_generation": key,
            "request_at_s": round((entry[3]-origin)/SECONDS, 3) if entry else None,
            "client_received_at_s": round((taken[3]-origin)/SECONDS, 3) if taken else None,
            "requester": entry[5] if entry else None,
            "service": service[5] if service else None,
            "request_message_id": entry[8] & 0xffffffff if entry else None,
            "response_message_id": response[8] & 0xffffffff if response else None,
            "service_role": next((ROLES.get(x[7], "unknown") for x in reversed(by[41])
                                  if service and x[5] == service[5] and x[3] <= service[3]),
                                 "unknown"),
            "request_to_service_ms": _round_ns(entry[3], service[3]) if entry and service else None,
            "service_to_reply_ms": _round_ns(service[3], response[3]) if service and response else None,
            "reply_to_client_ms": _round_ns(response[3], taken[3]) if response and taken else None,
            "selected_thread_wait_ms": _round_ns(wait[3], wait[4]) if wait else None,
            "complete_observed_ipc_chain": complete,
            "within_manual_loading_window": bool(
                complete and entry and taken and
                any(start <= entry[3] <= taken[3] <= end for start, end in windows)),
            "proved_playable_dependency": False,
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
    links = [p for p in audio["connections"] if p["identities_joined"]]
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
    if relays:
        audio["classification"] = "observed"
        total = sum(p["relay_discard_verified_bytes"] for p in relays)
        audio["first_late_stage"] = (
            f"At least {total} PCM bytes were lost at the identified speaker-relay "
            f"connection(s); this is proven downstream loss, not proof of its initial cause.")
        audio["strongest_observed_dependency"] = "specific socket connection PCM relay accept/discard/forward"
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
    else:
        audio["strongest_observed_dependency"] = "no complete audio shortfall chain observed"

    graphics = result["domains"]["gameplay"]
    joined = [x for x in graphics["swaps"] if x.get("joined") and x.get("post_playable")]
    stages = (("queue_delay_ms", "guest swap queue"),
              ("host_round_trip_ms", "GPU host request/return"),
              ("host_to_android_receive_ms", "GPU host display relay"),
              ("android_receive_to_apply_ms", "Android display apply"))
    # Compare only identity-joined frames from the marked post-playable interval.
    # No automatic assumption that those frames depict a changing Tiny You scene.
    if len(joined) >= 3 and all(x.get("total_swapend_to_android_apply_ms") is not None
                                for x in joined):
        fastest = min(joined, key=lambda x: x["total_swapend_to_android_apply_ms"])
        slowest = max(joined, key=lambda x: x["total_swapend_to_android_apply_ms"])
        differences = [(name, label, (slowest.get(name) or 0) - (fastest.get(name) or 0))
                       for name, label in stages if slowest.get(name) is not None
                       and fastest.get(name) is not None]
        positive = [(name, label, delta) for name, label, delta in differences if delta > 0]
        if positive:
            graphics["classification"] = "observed"
            max_delta = max(x[2] for x in positive)
            first = next(x for x in positive if x[2] == max_delta)
            graphics["same_window_comparison"] = {
                "worst_swap_key": slowest["swap_key"],
                "reference_swap_key": fastest["swap_key"],
                "worst_total_ms": slowest["total_swapend_to_android_apply_ms"],
                "reference_total_ms": fastest["total_swapend_to_android_apply_ms"],
                "largest_observed_stage_excess": first[1],
                "stage_excess_ms": round(first[2], 3),
                "same_game_scene_verified": False,
            }
            graphics["first_late_stage"] = (
                f"Largest measured relative delay in joined post-playable swaps: "
                f"{first[1]} +{first[2]:.3f} ms versus a faster observed frame; "
                "actual game-scene FPS and whether scenes match remain unknown.")
            graphics["strongest_observed_dependency"] = first[1]
    if "strongest_observed_dependency" not in graphics:
        graphics["strongest_observed_dependency"] = (
            "swap-to-present-to-Android identity chain"
            if any(x.get("joined") for x in graphics["swaps"]) else "none complete")

    loading = result["domains"]["loading"]
    # Manual opening/playable markers define the comparison window.
    candidates = [t for t in loading["transactions"]
                  if t["complete_observed_ipc_chain"]
                  and t["within_manual_loading_window"]]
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
            bool(p.get("identities_joined")),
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
    by = _events(records)
    phases = list(capture_phases(records)) if records else []
    playable = next((end for _, _, _, end, _ in phases if end is not None), None)
    partitions = {str(p): {"overwritten": value.get("overwritten", 0),
                           "missing": value.get("missing", 0), "dropped": value.get("dropped", 0)}
                  for p, value in sorted(coverage.items())}
    meta = _status_metadata(source_metadata, header.get("boot"))
    common = {"window_start_s": round((min(r[3] for r in records)-origin)/SECONDS, 3) if records else None,
              "window_end_s": round((max(r[4] for r in records)-origin)/SECONDS, 3) if records else None}
    result = {
        "schema": "ipa-v0.3.20-causal-assessment-v1",
        "recorder": {"schema": header["schema"], "boot": header.get("boot"),
                     "invalid_rows": invalid, "retention_by_partition": partitions,
                     "source": meta},
        "measurement_interval": common,
        "domains": {
            "audio": _audio(by, partitions.get("2"), origin),
            "gameplay": _graphics(by, partitions.get("3"), origin, playable),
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
    if invalid:
        result["limitations"].append(f"{invalid} invalid recorder rows excluded")
    if any(any(v.values()) for v in partitions.values()):
        result["limitations"].append("recorder retention loss; chains may be incomplete")
    return _select_examples(diagnose_observed_boundaries(result))


def human_assessment(result):
    source = result["recorder"]["source"]
    lines = [f"v0.3.20 causal assessment | boot {result['recorder']['boot']} | "
             f"source {source.get('source_revision') or 'unknown'}",
             f"Applied-boot identity: {'verified' if source['boot_join_verified'] else 'UNVERIFIED'}"]
    for key in EVENTS:
        item = result["domains"][key]
        lines.extend([f"{key.upper()}: {item['classification']}",
                      f"  Earliest defensible diagnosis: {item['first_late_stage']}",
                      f"  Scope: directly observed stages are not necessarily the initial cause; "
                      f"internal limit: {item['unobservable_boundary']}.",
                      f"  Next missing evidence: {'; '.join(item['missing_evidence']) or 'none at this sampled boundary'}"])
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
        if args.detail and not args.json:
            print("\n--- Detailed retained evidence ---\n" + describe(session))
    except (ValueError, OSError, KeyError, TypeError, OverflowError, zipfile.BadZipFile) as e:
        ap.exit(1, f"assessment unavailable: {e}\n")


if __name__ == "__main__":
    main()
