#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Acceptance tests: exact identities and absent edges must change conclusions."""
import io
import json
import unittest
import zipfile

from assessment import (assess_session, diagnose_observed_boundaries, human_assessment,
                        read_export, _select_examples)
from report import read_session

SEC = 1_000_000_000


class AssessmentTest(unittest.TestCase):
    def fixture(self, *, ambiguous_request=False, omit_playable=False, boot_match=True,
                omit_host_mapping=False, omit_audio_track=False):
        seq = {}
        rows = []

        def add(part, event, at, source, a=0, b=0, c=0, end=None):
            seq[part] = seq.get(part, 0) + 1
            rows.append([part, seq[part], event, int(at*SEC),
                         int((end if end is not None else at)*SEC), source, a, b, c])

        add(0, 12, 0.1, 0, 1, 1, 0)
        if not omit_playable:
            add(0, 12, 0.5, 0, 2, 1, 0)
        add(6, 41, 0.2, 40, 1, 7, 0)
        add(2, 121, 0.5, 600, 48000, 2, 32)
        add(2, 118, 0.7, 501, 600, 10, 11)
        if not omit_audio_track:
            add(1, 120, 0.8, 700, 10, 11, (48000 << 32) | 8)
        add(2, 100, 0.40, 600, 40, 6000, 1)
        add(2, 112, 0.65, 600, 40, 123, 6000)
        add(2, 101, 0.8, 600, 96000, 96000, 800)
        add(2, 135, 1.0, 501, 48000, 46000, 1500)
        add(2, 136, 1.0, 501, 400, 100, 600)
        add(1, 97, 1.1, 700, 2, 46000, 47000)
        add(1, 97, 1.2, 700, 14, 3, 4)
        add(2, 119, 1.8, 501, 46016, 0, 600)

        add(6, 41, 0.3, 20, 200, 6, 0)
        add(2, 131, 0.9, 20, 900, (1 << 32) | 44, 0)
        add(2, 131, 0.91, 20, 900, (3 << 32) | 44, 0)
        add(2, 131, 0.92, 20, 900, (4 << 32) | 44, 0)
        add(2, 132, 0.93, 20, 900, (5 << 32) | 44, 1, end=0.95)
        add(2, 131, 0.96, 20, 900, (6 << 32) | 44, 1)
        add(3, 60, 0.2, 555, 666, 0, 0)
        if not omit_host_mapping:
            add(3, 75, 0.93, 20, 44, (3 << 32), 555)
            add(3, 75, 0.96, 20, 44, (4 << 32), 555)
            add(3, 76, 1.0, 555, 44, 17, (1 << 32) | 1)
        add(3, 69, 1.0, 555, 17, 1, 1)
        add(6, 85, 0.4, 777, 11, 666, 0)
        add(4, 80, 1.01, 777, 17, 0, 0)
        add(4, 81, 1.03, 777, 17, 0, 0)

        reply = (2 << 32) | 9
        dest = (8 << 32) | 3
        add(2, 133, 0.60, 30, reply, dest, (1 << 32) | 31)
        if ambiguous_request:
            add(2, 133, 0.65, 30, reply, dest, (1 << 32) | 31)
        add(2, 133, 0.70, 40, reply, dest, (4 << 32) | 31)
        add(2, 133, 0.80, 40, reply, 30, (2 << 32) | 132)
        add(2, 133, 0.91, 30, reply, 51, (3 << 32) | 132)
        add(2, 134, 0.63, 30, reply, 51, 1, end=0.89)

        header = {"schema": 3, "clock": "monotonic_ns",
                  "boot": 99, "origin": 0, "cpu_ticks_per_second": 100}
        # Partition sequences are the identity, not the ordering across producers.
        wire = "\n".join(json.dumps(x) for x in [header, *rows,
                    *({"partition": p, "missing": 0, "dropped": 0, "overwritten": 0}
                      for p in range(8))]).encode()
        status = (
            "- iDroid: 0.3.20\n"
            + "Build: 0.3.20; iDroid pin: 4dd8a9ade0fcb81839612122e55c1730877cf5cc\n"
            + "Source revision: " + "a"*40 + "\n"
            + f"Recorder boot: {99 if boot_match else 100}\n"
            + "Recorder applied: true\n"
            + "Tiny You phase markers: manual within Frenzy\n")
        return wire, status

    def test_all_three_paths_have_exact_joins_not_timestamps(self):
        wire, status = self.fixture()
        session = read_session(io.BytesIO(wire))
        result = assess_session(session, status)
        self.assertTrue(result["recorder"]["source"]["boot_join_verified"])
        self.assertEqual(result["recorder"]["source"]["source_revision"], "a"*40)
        audio = result["domains"]["audio"]
        self.assertEqual(audio["joined_connections"], 1)
        self.assertEqual(audio["connections"][0]["forwarded_pcm_bytes"], 46000)
        self.assertEqual(audio["connections"][0]["android_reprimes"], 3)
        graphics = result["domains"]["gameplay"]
        self.assertEqual(graphics["fully_joined_swap_count"], 1)
        self.assertEqual(graphics["swaps"][0]["android_receive_to_apply_ms"], 20.0)
        loading = result["domains"]["loading"]
        self.assertEqual(loading["observed_complete_ipc_chains"], 1)
        self.assertEqual(loading["loading_attempts"][0]["load_to_playable_s"], 0.4)
        self.assertFalse(loading["transactions"][0]["proved_playable_dependency"])
        self.assertIn("OBSERVED", human_assessment(result).upper())
        self.assertIn("UNRESOLVED", human_assessment(result).upper())
        self.assertEqual(audio["classification"], "observed")
        # The fixture IPC exchange starts after Playable, so it must not
        # be promoted to a cause of the manual Opening/Playable interval.
        self.assertEqual(loading["classification"], "unresolved")
        self.assertEqual(graphics["classification"], "unresolved")
        self.assertEqual(audio["underlying_root_cause"], "unresolved")
        self.assertIn("CoreAudio", audio["unobservable_boundary"])

    def test_host_frame_request_without_return_is_not_a_completed_chain(self):
        wire, status = self.fixture()
        items = [json.loads(line) for line in wire.decode().splitlines()]
        # Remove the kPresent return while preserving the packet mapping and
        # Android timing; proximity cannot compensate for the missing return.
        items = [x for x in items
                 if not (isinstance(x, list) and len(x) == 9 and x[2] == 75
                         and x[7] >> 32 == 4)]
        encoded = ("\n".join(json.dumps(x) for x in items)).encode()
        result = assess_session(read_session(io.BytesIO(encoded)), status)
        self.assertEqual(result["domains"]["gameplay"]["fully_joined_swap_count"], 0)
        self.assertIn("matched GPU host call entry and result",
                      result["domains"]["gameplay"]["swaps"][0]["missing"])

    def test_reply_port_reuse_is_never_declared_a_join(self):
        wire, status = self.fixture(ambiguous_request=True)
        result = assess_session(read_session(io.BytesIO(wire)), status)
        self.assertEqual(result["domains"]["loading"]["observed_complete_ipc_chains"], 0)
        self.assertIn("ambiguous", result["domains"]["loading"]["transactions"][0]["missing"][0])

    def test_absent_host_mapping_or_track_does_not_match_by_time(self):
        wire, status = self.fixture(omit_host_mapping=True, omit_audio_track=True)
        result = assess_session(read_session(io.BytesIO(wire)), status)
        self.assertEqual(result["domains"]["gameplay"]["fully_joined_swap_count"], 0)
        self.assertEqual(result["domains"]["audio"]["joined_connections"], 0)

    def test_missing_playable_marker_does_not_imply_loading_duration(self):
        wire, status = self.fixture(omit_playable=True)
        result = assess_session(read_session(io.BytesIO(wire)), status)
        self.assertIsNone(result["domains"]["loading"]["loading_attempts"][0]["load_to_playable_s"])
        self.assertIsNone(result["domains"]["gameplay"]["post_playable_sampled_swaps"])

    def test_v0321_and_archived_v0320_build_provenance(self):
        wire, old = self.fixture()
        session = read_session(io.BytesIO(wire))
        self.assertTrue(assess_session(session, old)["recorder"]["source"]["boot_join_verified"])
        current = old.replace("- iDroid: 0.3.20", "- iDroid: 0.3.21")\
            .replace("Build: 0.3.20;", "Build: 0.3.21;")
        self.assertTrue(assess_session(session, current)["recorder"]["source"]["boot_join_verified"])
        for bad in (
            current.replace("Build: 0.3.21;", "Build: 0.3.22;"),
            current.replace("Recorder boot: 99", "Recorder boot: 101"),
            current.replace("4dd8a9ade0fcb81839612122e55c1730877cf5cc", "f" * 40),
        ):
            self.assertFalse(assess_session(session, bad)["recorder"]["source"]["boot_join_verified"])

    def test_runtime_build_mismatch_rejected_and_v0322_validated(self):
        wire, original = self.fixture()
        session = read_session(io.BytesIO(wire))
        v21_bad = original.replace("- iDroid: 0.3.20", "- iDroid: 0.3.21")
        self.assertFalse(assess_session(session, v21_bad)["recorder"]["source"]["boot_join_verified"])
        v22 = (original.replace("- iDroid: 0.3.20", "- iDroid: 0.3.22")
                       .replace("Build: 0.3.20;", "Build: 0.3.22;")
                       .replace("Source revision:", "App version: 0.3.22\nSource revision:"))
        self.assertTrue(assess_session(session, v22)["recorder"]["source"]["boot_join_verified"])
        self.assertFalse(assess_session(
            session, v22.replace("App version: 0.3.22", "App version: 0.3.21")
        )["recorder"]["source"]["boot_join_verified"])

    def test_v0322_through_v0330_strict_provenance_and_legacy_compatibility(self):
        wire, v20 = self.fixture()
        session = read_session(io.BytesIO(wire))
        self.assertTrue(assess_session(session, v20)["recorder"]["source"]["boot_join_verified"])
        for patch in range(22, 31):
            version = f"0.3.{patch}"
            good = (v20.replace("- iDroid: 0.3.20", "- iDroid: " + version)
                       .replace("Build: 0.3.20;", "Build: " + version + ";")
                       .replace("Source revision:", "App version: " + version + "\nSource revision:"))
            result = assess_session(session, good)
            self.assertTrue(result["recorder"]["source"]["boot_join_verified"], version)
            self.assertEqual(result["domains"]["loading"]["loading_attempts"][0]["load_to_playable_s"], 0.4)
            self.assertEqual(result["domains"]["audio"]["connection_count"], 1)
            self.assertEqual(result["domains"]["gameplay"]["fully_joined_swap_count"], 1)
            self.assertIn("verified", human_assessment(result))
            for bad in (
                good.replace(version, "0.3.31"),
                good.replace("App version: " + version + "\n", ""),
                good.replace("App version: " + version, "App version: 0.3.21"),
                good.replace("Source revision: " + "a"*40, "Source revision: bogus"),
                good.replace("Recorder boot: 99", "Recorder boot: 100"),
                good.replace("Recorder applied: true", "Recorder applied: false"),
                good.replace("4dd8a9ade0fcb81839612122e55c1730877cf5cc", "b"*40),
                good + "\nApp version: " + version,
                good + "\nSource revision: " + "a"*40,
                good + "\nRecorder applied: true",
                good.replace("Build: " + version, "Build: 0.3.99"),
            ):
                invalid = assess_session(session, bad)
                self.assertFalse(invalid["recorder"]["source"]["boot_join_verified"])
                self.assertEqual(invalid["domains"]["audio"]["connection_count"], 0)
            blank = assess_session(session, "")
            self.assertFalse(blank["recorder"]["source"]["boot_join_verified"])
        # Older exports did not include App version. v0.3.22 did.
        v21 = (v20.replace("- iDroid: 0.3.20", "- iDroid: 0.3.21")
                   .replace("Build: 0.3.20;", "Build: 0.3.21;"))
        self.assertTrue(assess_session(session, v21)["recorder"]["source"]["boot_join_verified"])
        v22 = (v21.replace("0.3.21", "0.3.22"))
        self.assertFalse(assess_session(session, v22)["recorder"]["source"]["boot_join_verified"])

    def test_actual_guest_webkit_gpu_method_evidence_not_system_ui_proxy(self):
        def append(add):
            add(6, 41, 0.25, 35, 350, 5, 0)  # WebKit image identity
            add(2, 138, 0.70, 35, 263, 744, 0, end=0.77)
            add(2, 139, 0.80, 35, 263, 25, 135_000_000, end=1.80)
        result = self.with_events(append)
        gpu = result["domains"]["gameplay"]
        self.assertTrue(gpu["guest_webkit_activity_present"])
        self.assertEqual(len(gpu["guest_webkit_app_gpu_activity"]), 1)
        self.assertEqual(gpu["guest_webkit_app_gpu_activity"][0]["count"], 25)
        self.assertTrue(gpu["guest_webkit_app_gpu_activity"][0]["is_selected_game_or_webkit"])
        self.assertFalse(gpu["guest_webkit_app_gpu_slow_calls"][0]["actual_game_frame_stall_verified"])
        self.assertEqual(gpu["classification"], "unresolved")

    def test_boot_mismatch_cannot_claim_verified_source(self):
        wire, status = self.fixture(boot_match=False)
        result = assess_session(read_session(io.BytesIO(wire)), status)
        self.assertFalse(result["recorder"]["source"]["boot_join_verified"])
        self.assertTrue(result["recorder"]["source"]["missing"])
        self.assertTrue(all(x["classification"] == "unresolved" for x in result["domains"].values()))
        self.assertEqual(result["domains"]["gameplay"]["fully_joined_swap_count"], 0)

    def test_most_delayed_joined_post_playable_stage_is_exposed_as_observation(self):
        # A speed difference among matched post-playable frames is an observable
        # stage comparison, not automatically a cause of scene-motion stutter.
        frame = lambda key, total, queue: {
            "swap_key": key, "joined": True, "post_playable": True,
            "attempt": 1, "guest_owner": 20, "guest_image": 200,
            "gpu_host_id": 555, "android_generation": 777,
            "total_swapend_to_android_apply_ms": total,
            "queue_delay_ms": queue, "host_round_trip_ms": 3.0,
            "host_to_android_receive_ms": 2.0,
            "android_receive_to_apply_ms": 3.0,
        }
        report = {"domains": {
            "audio": {"connections": [], "first_late_stage": "unresolved"},
            "gameplay": {"swaps": [frame(1, 12, 2), frame(2, 15, 4),
                                  frame(3, 73, 62)], "first_late_stage": "unresolved"},
            "loading": {"transactions": [], "loading_attempts": [],
                        "first_late_stage": "unresolved"},
        }}
        diagnose_observed_boundaries(report)
        actual = report["domains"]["gameplay"]["same_window_comparison"]
        self.assertEqual(actual["largest_observed_stage_excess"], "guest swap queue")
        self.assertEqual(actual["stage_excess_ms"], 60.0)
        self.assertFalse(actual["same_game_scene_verified"])

    def test_audio_observed_relay_loss_is_distinguished_from_opaque_upstream(self):
        report = {"domains": {
            "audio": {"connections": [{"identities_joined": True,
                                        "relay_discard_verified_bytes": 6400}],
                      "first_late_stage": "unresolved"},
            "gameplay": {"swaps": [], "first_late_stage": "unresolved"},
            "loading": {"transactions": [], "loading_attempts": [],
                        "first_late_stage": "unresolved"},
        }}
        diagnose_observed_boundaries(report)
        msg = report["domains"]["audio"]["first_late_stage"]
        self.assertIn("6400 PCM bytes", msg)
        self.assertIn("not proof of its initial cause", msg)

    def test_one_zip_yields_json_and_human_report(self):
        wire, status = self.fixture()
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as z:
            z.writestr("performance-current.jsonl", wire)
            z.writestr("device.txt", status)
        buffer.seek(0)
        with zipfile.ZipFile(buffer) as z:
            session, metadata = read_export(z)
        result = assess_session(session, metadata)
        self.assertIn("domains", json.loads(json.dumps(result)))
        self.assertIn("AUDIO:", human_assessment(result))
        self.assertEqual(result["recorder"]["boot"], 99)

    def test_missing_export_or_stale_boot_fails_closed(self):
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as z:
            z.writestr("device.txt", "test")
        buffer.seek(0)
        with zipfile.ZipFile(buffer) as z:
            with self.assertRaisesRegex(ValueError, "missing a performance"):
                read_export(z)


    def with_events(self, append, edit=None):
        """Keep the actual schema-3 ZIP/session and add later retained events."""
        wire, status = self.fixture()
        pieces = [json.loads(line) for line in wire.decode().splitlines()]
        rows = [piece for piece in pieces if isinstance(piece, list)]
        coverage = [piece for piece in pieces if isinstance(piece, dict)
                    and "partition" in piece]
        seq = {}
        for row in rows:
            seq[row[0]] = max(seq.get(row[0], 0), row[1])

        def add(part, event, at, source, a=0, b=0, c=0, end=None):
            seq[part] = seq.get(part, 0) + 1
            rows.append([part, seq[part], event, int(at * SEC),
                         int((end if end is not None else at) * SEC),
                         source, a, b, c])

        append(add)
        if edit:
            edit(rows)
        content = "\n".join(json.dumps(x) for x in [pieces[0], *rows, *coverage]).encode()
        return assess_session(read_session(io.BytesIO(content)), status)

    def test_v0321_new_policy_and_gpu_spans_have_no_false_causal_join(self):
        from report import valid_event
        self.assertTrue(valid_event(3, 2, 137))
        self.assertTrue(valid_event(3, 3, 77))
        self.assertTrue(valid_event(3, 2, 138))
        self.assertFalse(valid_event(3, 2, 140))
        self.assertFalse(valid_event(3, 3, 78))

        def appended(add):
            # Mach time constraint is only an acknowledged request, not an RT boost
            # or a proof that the target was the PCM writer.
            add(2, 137, 0.75, 40, 123, 2, 1 << 32)
            # A 50ms GPU host method response may be unrelated to scene production.
            add(3, 77, 0.9, 20, 6, 555, 0, end=0.95)

        result = self.with_events(appended)
        audio = result["domains"]["audio"]["audio_time_constraint_requests"]
        gpu = result["domains"]["gameplay"]["slow_gpu_method_spans"]
        self.assertEqual(len(audio), 1)
        self.assertTrue(audio[0]["thread_target_found"])
        self.assertFalse(audio[0]["verified_pcm_writer_target"])
        self.assertEqual(len(gpu), 1)
        self.assertEqual(gpu[0]["duration_ms"], 50.0)
        self.assertFalse(gpu[0]["blocked_guest_frame_producer_verified"])
        self.assertEqual(result["domains"]["loading"]["classification"], "unresolved")

    def test_identity_verified_writer_queue_deltas_correlate_but_do_not_claim_causality(self):
        def append(add):
            # 112 = speaker, writer guest pid/alias/image. 111 maps guest
            # alias to exact Linux thread identity. 122 success belongs to
            # the same speaker and writer after each 116 schedstat snapshot.
            add(2, 112, 0.65, 600, 40, 123, 6000)
            add(6, 111, 0.66, 40, 123, 777, 6000)
            add(1, 116, 0.82, 777, 900_000_000, 50_000_000, 12)
            add(1, 122, 0.83, 600, 123, 777, 0)
            add(1, 97, 0.96, 700, 10, 0, 0)  # exact downstream re-prime
            add(1, 116, 1.11, 777, 1_080_000_000, 180_000_000, 14)
            add(1, 122, 1.12, 600, 123, 777, 0)
            add(1, 116, 1.42, 777, 1_380_000_000, 183_000_000, 17)
            add(1, 122, 1.43, 600, 123, 777, 0)
        result = self.with_events(append)
        audio = result["domains"]["audio"]
        connection = next(p for p in audio["connections"] if p["connection"] == 501)
        self.assertEqual(connection["writer_scheduler_samples"], 3)
        self.assertEqual(connection["verified_queue_intervals"], 2)
        self.assertEqual(connection["max_writer_queue_ms"], 130.0)
        self.assertEqual(connection["min_writer_queue_ms"], 3.0)
        self.assertEqual(connection["writer_queue_at_reprime_ms"], 130.0)
        self.assertEqual(connection["reprime_overlapping_queue_intervals"], 1)
        self.assertEqual(connection["max_writer_queue_interval"]["running_ms"], 180.0)
        self.assertEqual(audio["classification"], "observed")
        self.assertIn("not proof of its initial cause", audio["first_late_stage"])
        self.assertIn("correlation only", audio["additional_observed_boundary"])
        self.assertIn("Additional observation:", human_assessment(result))

        # When the relay counters show no loss, the exact-writer scheduling
        # overlap must be described, but never promoted to proved causation.
        def reprime_without_relay_loss(add):
            append(add)
        def zero_relay_loss(rows):
            for row in rows:
                if row[2] == 135 and row[5] == 501:
                    row[8] = 2000
                if row[2] == 136 and row[5] == 501:
                    row[6] = row[7] = 0
        downstream = self.with_events(reprime_without_relay_loss, zero_relay_loss)["domains"]["audio"]
        self.assertEqual(downstream["classification"], "observed")
        self.assertIn("130.000 ms", downstream["first_late_stage"])
        self.assertIn("does not prove the cause", downstream["first_late_stage"])

        def stale(add):
            append(add)
            # Direct status=3 is a stale target, not an identity-verified sample.
            # Add a newer 122 failure in place of successful proof using
            # a separate speaker/alias; all 3 original success polls are
            # intentionally matched by speaker 600, so this cannot affect them.
            add(1, 122, 1.43, 601, 123, 777, 3)
        # A bogus status from a different speaker cannot revoke correct polls;
        # tampered identity must never count as a valid pair in isolation.
        other = self.with_events(stale)["domains"]["audio"]["connections"][0]
        self.assertEqual(other["verified_queue_intervals"], 2)

        def missing_healthy_polls(add):
            add(2, 112, 0.65, 600, 40, 123, 6000)
            add(6, 111, 0.66, 40, 123, 777, 6000)
            add(1, 116, 0.82, 777, 900_000_000, 50_000_000, 12)
            add(1, 122, 0.83, 600, 123, 777, 3)
            add(1, 116, 1.11, 777, 1_080_000_000, 180_000_000, 14)
            add(1, 122, 1.12, 600, 123, 777, 5)
        absent = self.with_events(missing_healthy_polls)["domains"]["audio"]["connections"][0]
        self.assertEqual(absent["writer_scheduler_samples"], 0)
        self.assertIsNone(absent["max_writer_queue_ms"])

    def test_late_relay_discard_is_ranked_after_all_connections(self):
        late = 1139

        def append(add):
            for i in range(40):
                t = 2.0 + i * 0.15
                conn, speaker, server, app, track = 1100+i, 800+i, 900+i, 1000+i, 1200+i
                lost = 3000 if i == 39 else 0
                add(2, 121, t - 0.005, speaker, 48000, 2, 32)
                add(2, 118, t, conn, speaker, server, app)
                add(1, 120, t + 0.002, track, server, app, (48000 << 32) | 8)
                add(2, 100, t - 0.01, speaker, server, 1400+i, 1)
                add(1, 97, t + 0.065, track, 2, 10000-lost, 10000-lost)
                add(2, 112, t + 0.003, speaker, server, 1300+i, 1400+i)
                add(2, 101, t + 0.04, speaker, 10000, 10000, 1)
                add(2, 135, t + 0.05, conn, 10000, 10000-lost, 0)
                add(2, 136, t + 0.051, conn, lost, 0, speaker)
                add(1, 97, t + 0.07, track, 14, 0, 0)
                add(2, 119, t + 0.09, conn, 10000-lost+16, 0, speaker)
        result = self.with_events(append)["domains"]["audio"]
        self.assertEqual(result["connection_count"], 41)
        self.assertEqual(result["joined_connections"], 41)
        self.assertEqual(result["classification"], "observed")
        self.assertIn("3500 PCM bytes", result["first_late_stage"])
        self.assertEqual(len(result["connections"]), 32)
        self.assertEqual(result["truncated_connections"], 9)
        self.assertEqual(result["connections"][0]["connection"], late)

    def test_late_stalled_swap_keeps_fast_comparison_beyond_first_40(self):
        late_key = 1944

        def append(add):
            for i in range(45):
                t = 2.0 + i * 0.15
                swap, token, frame = 300+i, 1900+i, 500+i
                slow = i == 44
                # Real guest SwapEnd entry/enqueue/dequeue, host kPresent
                # entry/return, exact packet mapping and Android receive/apply.
                add(2, 131, t, 20, token, (1 << 32) | swap, 0)
                add(2, 131, t+0.01, 20, token, (3 << 32) | swap, 0)
                add(2, 131, t+(0.6 if slow else 0.02), 20,
                    token, (4 << 32) | swap, 0)
                add(2, 131, t+(0.69 if slow else 0.075), 20,
                    token, (6 << 32) | swap, 0)
                add(3, 75, t+(0.65 if slow else 0.04), 20, swap, (3 << 32), 555)
                add(3, 75, t+(0.68 if slow else 0.07), 20, swap, (4 << 32), 555)
                add(3, 76, t+(0.70 if slow else 0.08), 555, swap, frame, (1 << 32) | 1)
                add(3, 69, t+(0.70 if slow else 0.08), 555, frame, 1, 1)
                add(4, 80, t+(0.76 if slow else 0.09), 777, frame, 0, 0)
                add(4, 81, t+(0.85 if slow else 0.11), 777, frame, 0, 0)
        result = self.with_events(append)["domains"]["gameplay"]
        self.assertEqual(result["fully_joined_swap_count"], 46)
        self.assertEqual(result["classification"], "observed")
        self.assertEqual(result["same_window_comparison"]["worst_swap_key"], late_key)
        self.assertEqual(result["truncated_swaps"], 6)
        self.assertEqual(len(result["swaps"]), 40)
        self.assertIn(late_key, [p["swap_key"] for p in result["swaps"]])
        self.assertIn(result["same_window_comparison"]["reference_swap_key"],
                      [p["swap_key"] for p in result["swaps"]])

    def test_late_loading_ipc_wait_is_not_lost_at_30_transaction_cap(self):
        late_reply = (6000 << 32) | 1

        def emit(add, i, t, wait):
            reply, dest = ((5000+i) << 32) | (i+1), ((7000+i) << 32) | (i+2)
            requester, provider = 300+i, 400+i
            add(2, 133, t, requester, reply, dest, (1 << 32) | 31)
            add(2, 133, t + 0.001, provider, reply, dest, (4 << 32) | 31)
            add(2, 133, t + wait - 0.004, provider, reply, requester, (2 << 32) | 132)
            add(2, 133, t + wait, requester, reply, 51, (3 << 32) | 132)
            add(2, 134, t + 0.001, requester, reply, 51, 1, end=t + wait - 0.002)
            return reply

        def append(add):
            for i in range(36):
                emit(add, i, 0.105 + i * 0.0025, 0.03)
            # Last candidate has a larger wait but a reply before the owner
            # marked Playable (0.5s) and unique reply-port generation.
            requester, provider, dest = 9001, 9002, (10000 << 32) | 3
            t, wait = 0.20, 0.295
            add(2, 133, t, requester, late_reply, dest, (1 << 32) | 31)
            add(2, 133, t + 0.001, provider, late_reply, dest, (4 << 32) | 31)
            add(2, 133, t + wait - 0.004, provider, late_reply, requester, (2 << 32) | 132)
            add(2, 133, t + wait, requester, late_reply, 51, (3 << 32) | 132)
            add(2, 134, t + 0.001, requester, late_reply, 51, 1, end=t + wait - 0.002)
        result = self.with_events(append)["domains"]["loading"]
        self.assertEqual(result["observed_complete_ipc_chains"], 38)
        self.assertEqual(result["classification"], "observed")
        self.assertEqual(result["longest_matched_loading_wait"]["reply_port_generation"], late_reply)
        self.assertEqual(result["truncated_transactions"], 8)
        self.assertIn(late_reply, [x["reply_port_generation"] for x in result["transactions"]])
        self.assertFalse(result["longest_matched_loading_wait"]["proves_game_readiness"])



    def test_loading_marker_boundary_uses_original_ns_not_rounded_seconds(self):
        reply = (9000 << 32) | 1
        dest = (9001 << 32) | 2

        def append(add):
            add(2, 133, 0.465, 31, reply, dest, (1 << 32) | 31)
            add(2, 133, 0.466, 41, reply, dest, (4 << 32) | 31)
            add(2, 133, 0.499, 41, reply, 31, (2 << 32) | 132)
            add(2, 133, 0.5004, 31, reply, 51, (3 << 32) | 132)
            add(2, 134, 0.470, 31, reply, 51, 1, end=0.5002)
        result = self.with_events(append)["domains"]["loading"]
        outside = next(x for x in result["transactions"]
                       if x["reply_port_generation"] == reply)
        self.assertTrue(outside["complete_observed_ipc_chain"])
        self.assertEqual(outside["client_received_at_s"], 0.5)
        self.assertFalse(outside["within_manual_loading_window"])
        self.assertEqual(result["classification"], "unresolved")
        self.assertNotIn("longest_matched_loading_wait", result)



    def test_audit_graphics_rejects_coalescing_reversed_calls_and_receive(self):
        for defect in ("coalesced", "reversed_host", "early_receive", "conflicting_owner"):
            def edit(rows):
                if defect == "coalesced":
                    next(r for r in rows if r[2] == 131 and r[7] >> 32 == 6)[7] = (9 << 32) | 44
                elif defect == "reversed_host":
                    r = next(r for r in rows if r[2] == 75 and r[7] >> 32 == 4)
                    r[3] = r[4] = 920_000_000
                elif defect == "early_receive":
                    r = next(r for r in rows if r[2] == 80)
                    r[3] = r[4] = 990_000_000
                else:
                    next(r for r in rows if r[2] == 131 and r[7] >> 32 == 4)[5] = 999
            with self.subTest(defect=defect):
                g = self.with_events(lambda add: None, edit)["domains"]["gameplay"]
                self.assertEqual(g["fully_joined_swap_count"], 0)
                self.assertFalse(g["swaps"][0]["active_game_scene_verified"])

    def test_audit_audio_requires_writer_and_conserved_in_lifetime_pairs(self):
        for defect in ("no_writer", "nonconservation", "after_close"):
            def edit(rows):
                if defect == "no_writer":
                    rows[:] = [r for r in rows if r[2] != 112]
                elif defect == "nonconservation":
                    next(r for r in rows if r[2] == 135)[6] = 1
                else:
                    r = next(r for r in rows if r[2] == 136)
                    r[3] = r[4] = 3 * SEC
            with self.subTest(defect=defect):
                audio = self.with_events(lambda add: None, edit)["domains"]["audio"]
                self.assertEqual(audio["joined_connections"], 0)
                self.assertEqual(audio["relay_joined_connections"], 1 if defect == "no_writer" else 0)
                self.assertEqual(audio["classification"], "observed" if defect == "no_writer" else "unresolved")

    def test_no_client_loss_distinct_intervals_not_cumulative_sum(self):
        def append(add):
            add(2, 106, 0.05, 601, 0, 0, 1)
            add(2, 129, 0.15, 601, 200, 0, 0)
            add(2, 129, 0.25, 601, 200, 0, 0)
            add(2, 129, 0.35, 601, 450, 0, 0)
        audio = self.with_events(append)["domains"]["audio"]
        self.assertEqual(audio["no_client_discard_verified_bytes"], 450)
        self.assertEqual([x["discarded_bytes"] for x in audio["no_client_incidents"]], [200, 250])
        self.assertEqual(len(audio["incidents"]), 3)  # two no-client + one relay interval

    def test_audit_ipc_rejects_wrong_waiter_recipient_or_timeout(self):
        for defect in ("wrong_wait_process", "wrong_wait_thread", "wrong_recipient", "timeout"):
            def edit(rows):
                wait = next(r for r in rows if r[2] == 134)
                if defect == "wrong_wait_process":
                    wait[5] = 999
                elif defect == "wrong_wait_thread":
                    wait[7] = 999
                elif defect == "timeout":
                    wait[8] = 2
                else:
                    next(r for r in rows if r[2] == 133 and r[8] >> 32 == 2)[7] = 999
            with self.subTest(defect=defect):
                result = self.with_events(lambda add: None, edit)["domains"]["loading"]
                self.assertEqual(result["observed_complete_ipc_chains"], 0)

    def test_incident_output_covers_all_retained_loading_waits(self):
        def append(add):
            for i in range(3):
                t = 0.11 + i * .1
                reply, dest = ((1000+i) << 32) | 9, (8 << 32) | 3
                add(2, 133, t, 30, reply, dest, (1 << 32) | 31)
                add(2, 133, t+.001, 40, reply, dest, (4 << 32) | 31)
                add(2, 133, t+.025+i*.005, 40, reply, 30, (2 << 32) | 132)
                add(2, 134, t+.002, 30, reply, 51, 1, end=t+.04+i*.005)
                add(2, 133, t+.045+i*.005, 30, reply, 51, (3 << 32) | 132)
        loading = self.with_events(append)["domains"]["loading"]
        self.assertEqual(len(loading["incidents"]), 3)
        self.assertTrue(all(x["classification"] == "observed" for x in loading["incidents"]))
        self.assertIsNotNone(loading["incidents"][-1]["reference_reply_port_generation"])

    def test_socket_pcm_bound_includes_skips_and_allows_late_drain(self):
        def append(add):
            add(1, 97, 1.90, 700, 3, 800, 0)
            add(1, 110, 1.91, 700, 1, 310, 48000)
            add(1, 97, 1.95, 700, 11)
        for read, valid in ((45200, True), (45208, False), (4600000, False)):
            def edit(rows):
                row = next(r for r in rows if r[2] == 97 and r[6] == 2)
                row[7] = read
            with self.subTest(read=read):
                audio = self.with_events(append, edit)["domains"]["audio"]
                self.assertEqual(audio["joined_connections"], int(valid))
                self.assertEqual(audio["connections"][0]["socket_pcm_limit_bytes"], 46000)
                self.assertEqual(audio["connections"][0]["playback_head_frames"], 310)
                self.assertEqual(audio["relay_joined_connections"], 1)

    def test_repeated_guest_waits_explain_extra_time_before_host_call(self):
        def edit(rows):
            r = next(r for r in rows if r[2] == 132)
            r[3:5] = [925000000, 926000000]
            r[7] = (12 << 32) | 44

        def append(add):
            for stage, t in ((1, 2), (3, 2.01), (4, 2.02), (6, 2.46)):
                add(2, 131, t, 20, 901, (stage << 32) | 48, int(stage == 6))
            for begin, end in ((2.025, 2.425), (2.425, 2.426)):
                add(2, 132, begin, 20, 901, (12 << 32) | 48, 1, end=end)
            add(3, 75, 2.43, 20, 48, 3 << 32, 555)
            add(3, 75, 2.46, 20, 48, 4 << 32, 555)
            add(3, 76, 2.50, 555, 48, 18, (1 << 32) | 1)
            add(3, 69, 2.50, 555, 18, 1, 1)
            add(4, 80, 2.51, 777, 18)
            add(4, 81, 2.53, 777, 18)

        g = self.with_events(append, edit)["domains"]["gameplay"]
        slow = next(x for x in g["incidents"] if x["swap_key"] == 901)
        self.assertEqual(slow["first_observable_stage"], "guest GPU event wait")
        self.assertEqual(slow["first_stage_excess_ms"], 400)
        self.assertEqual(slow["total_ms"] - slow["reference_total_ms"], 400)
        unmatched = self.with_events(append)["domains"]["gameplay"]["incidents"]
        slow = next(x for x in unmatched if x["swap_key"] == 901)
        self.assertEqual(slow["classification"], "unresolved")
        self.assertEqual(slow["observed_duration_ms"], 401)
        self.assertNotIn("first_stage_excess_ms", slow)

    def test_writer_supply_and_android_boundaries(self):
        for defect in ("owner", "zero", "no_playback", "no_open"):
            def edit(rows):
                if defect == "owner":
                    next(r for r in rows if r[2] == 112)[6] = 888
                elif defect == "zero":
                    next(r for r in rows if r[2] == 101)[7] = 0
                else:
                    rows[:] = [r for r in rows if r[2] != (97 if defect == "no_playback" else 100)]
            with self.subTest(defect=defect):
                a = self.with_events(lambda add: None, edit)["domains"]["audio"]
                self.assertEqual(a["joined_connections"], 0)
                self.assertEqual(a["relay_joined_connections"], 1)

    def test_partial_tail_preserves_earlier_loss(self):
        a = self.with_events(lambda add: add(2, 135, 1.5, 501, 49000, 48000, 500))["domains"]["audio"]
        self.assertEqual(a["incidents"][0]["classification"], "observed")
        self.assertIn("500 PCM bytes", a["first_late_stage"])
        self.assertTrue(a["connections"][0]["incomplete_counter_tail"])

    def test_host_and_peer_must_exist_at_delivery(self):
        for event in (75, 85, 60):
            def edit(rows):
                r = next(x for x in rows if x[2] == event)
                if event == 75:
                    r[8] = 0
                else:
                    r[3] = r[4] = 2 * SEC
            with self.subTest(event=event):
                g = self.with_events(lambda add: None, edit)["domains"]["gameplay"]
                self.assertEqual(g["fully_joined_swap_count"], 0)

    def test_compiler_reserved_edges_need_unique_sender_image_and_terminal(self):
        for case in ("joined", "discarded", "wrong_image", "wrong_sender", "ambiguous"):
            def add_rows(add):
                dest = (8 << 32) | 3
                for token in ([777, 778] if case == "ambiguous" else [777]):
                    add(2, 107, .601, 999 if case == "wrong_sender" else 30, token, 0, 1)
                    add(2, 123, .602, token, 40, 1, dest)
                    add(2, 107, .701, 40, token, 0, 3 if case == "discarded" else 2)
                    add(2, 124, .702, token, 0 if case == "discarded" else 40,
                        2 if case == "wrong_image" else 1, dest)
            with self.subTest(case=case):
                t = self.with_events(add_rows)["domains"]["loading"]["transactions"][0]
                self.assertEqual(t["compiler_message_token"], 777 if case == "joined" else None)
                self.assertFalse(t["proved_playable_dependency"])

    def test_unjoined_audio_loss_does_not_displace_verified_connection(self):
        # A malformed speaker/track identity can carry numeric counters.
        # Such rows cannot crowd out a later, properly joined loss incident.
        links = [{
            "connection": i, "identities_joined": False,
            "relay_discard_verified_bytes": 100000,
            "android_reprimes": 0,
        } for i in range(40)]
        links.append({
            "connection": 999, "identities_joined": True,
            "relay_discard_verified_bytes": 1000,
            "android_reprimes": 1,
        })
        report = {"domains": {
            "audio": {"connections": links, "unmatched_connection_ids": []},
            "gameplay": {"swaps": []},
            "loading": {"transactions": [], "loading_attempts": []},
        }}
        _select_examples(report)
        output = report["domains"]["audio"]
        self.assertEqual(output["connections"][0]["connection"], 999)
        self.assertEqual(output["truncated_connections"], 9)



if __name__ == "__main__":
    unittest.main()
