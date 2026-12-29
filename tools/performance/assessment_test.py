#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Acceptance tests: exact identities and absent edges must change conclusions."""
import io
import json
import unittest
import zipfile

from assessment import assess_session, diagnose_observed_boundaries, human_assessment, read_export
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
        add(2, 101, 0.8, 600, 96000, 96000, 800)
        add(2, 135, 1.0, 501, 48000, 46000, 1500)
        add(2, 136, 1.0, 501, 400, 100, 600)
        add(1, 97, 1.1, 700, 2, 46000, 47000)
        add(1, 97, 1.2, 700, 14, 3, 4)
        add(2, 119, 1.8, 501, 46016, 0, 600)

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
            "Build: 0.3.19; iDroid pin: 4dd8a9ade0fcb81839612122e55c1730877cf5cc\n"
            + "Source revision: " + "a"*40 + "\n"
            + "Boot: boot-uuid-1\n"
            + f"Recorder boot: {99 if boot_match else 100}\n"
            + "Recorder applied: true\n"
            + "Requested: On; last boot: On — Not exercised\n"
            + "JIT PAuth optimization: requested true; Last boot: Activated\n")
        return wire, status

    def test_all_three_paths_have_exact_joins_not_timestamps(self):
        wire, status = self.fixture()
        session = read_session(io.BytesIO(wire))
        result = assess_session(session, status)
        self.assertTrue(result["recorder"]["source"]["boot_join_verified"])
        self.assertTrue(result["recorder"]["source"]["experiments"]["JIT PAuth optimization"]["activated"])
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
        self.assertIn("inconclusive", human_assessment(result))

    def test_host_frame_request_without_return_is_not_a_completed_chain(self):
        wire, status = self.fixture()
        items = [json.loads(line) for line in wire.decode().splitlines()]
        # Remove the kPresent return while preserving the packet mapping and
        # Android timing; proximity cannot compensate for the missing return.
        items = [x for x in items
                 if not (isinstance(x, list) and len(x) == 9 and x[2] == 75
                         and x[7] >> 32 == 4)]
        encoded = ("\\n".join(json.dumps(x) for x in items)).encode()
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

    def test_boot_mismatch_cannot_credit_requested_toggle(self):
        wire, status = self.fixture(boot_match=False)
        result = assess_session(read_session(io.BytesIO(wire)), status)
        self.assertFalse(result["recorder"]["source"]["boot_join_verified"])
        self.assertIsNone(result["recorder"]["source"]["experiments"]["JIT PAuth optimization"]["activated"])

    def test_most_delayed_joined_post_playable_stage_is_exposed_as_observation(self):
        # A speed difference among matched post-playable frames is an observable
        # stage comparison, not automatically a cause of scene-motion stutter.
        frame = lambda key, total, queue: {
            "swap_key": key, "joined": True, "post_playable": True,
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
            z.writestr("experiment-status.txt", status)
            z.writestr("device.txt", "test")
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


if __name__ == "__main__":
    unittest.main()
