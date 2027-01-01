# SPDX-License-Identifier: GPL-3.0-or-later
import io
import json
import unittest

from report import MS, describe, read_session, valid_event


class ReportTest(unittest.TestCase):
    def summarize(self, rows, schema=1):
        lines = [{"schema": schema, "clock": "monotonic_ns", "boot": 1,
                  "origin": 1 * MS, "cpu_ticks_per_second": 100}]
        lines.extend([part, seq, event, begin * MS, end * MS, source, a, b, c]
                     for seq, (part, event, begin, end, source, a, b, c) in enumerate(rows, 1))
        lines.extend({"partition": part, "missing": 0, "dropped": 0} for part in range(6 if schema == 1 else 8))
        return describe(read_session(io.BytesIO("\n".join(map(json.dumps, lines)).encode())))

    def test_writer_intervals_require_adjacent_valid_polls_and_stable_identity(self):
        def pair(time, running, queued, identity=22, status=0):
            return [(1, 116, time, time, identity, running * MS, queued * MS, time),
                    (1, 122, time, time, 33, 44, identity, status)]
        rows = (pair(10, 0, 0) + pair(1010, 125, 25) + pair(1110, 150, 40, status=3)
                + pair(1200, 190, 50) + pair(1300, 200, 70, identity=23)
                + pair(1400, 205, 80) + pair(1500, 1, 1) + pair(4000, 2, 2))
        self.assertIn("Adjacent writer intervals 1 covering 1.000s, running 0.125s, runnable waiting 0.025s",
                      self.summarize(rows, schema=3))

    def test_writer_reasons_and_audio_counters_follow_apply_generation(self):
        rows = [(4, 81, 1, 1, 1, 99, 0, 0), (4, 81, 150, 150, 2, 70, 0, 0),
                (4, 81, 210, 210, 1, 100, 0, 0), (1, 122, 30, 30, 1, 2, 3, 12),
                (1, 97, 149, 149, 3, 5, 4, 0), (1, 97, 255, 255, 3, 5, 7, 0),
                (1, 97, 190, 190, 3, 14, 2, 4), (4, 80, 198, 198, 2, 2, 3, 0)]
        report = self.summarize(rows, schema=3)
        self.assertIn("12 initial process stat=1", report)
        self.assertEqual(report.count("Apply gap #"), 1)
        self.assertIn("matching generation receipts 0, audio counter samples 1, observed underrun delta events total 4", report)

    def test_schema_three_recent_events_are_not_discarded(self):
        # Legacy exports use these exact partitions/IDs. Retired PCM priority event 126 is rejected. Earlier reporter
        # silently discarded all three (and falsely declared their evidence missing).
        header = {"schema": 3, "clock": "monotonic_ns", "boot": 1,
                  "origin": 1000000, "cpu_ticks_per_second": 100}
        rows = [
            [6, 1, 111, 1900000, 1900000, 1, 12567, 375, 1],
            [2, 1, 112, 1900000, 1900000, 643, 1, 12567, 1],
            [1, 1, 125, 2000000, 2000000, 375, -6, 0, 0],
            [1, 2, 116, 2010000, 2010000, 375, 100, 20, 1],
            [1, 3, 122, 2020000, 2020000, 643, 12567, 375, 0],
            [2, 2, 126, 2100000, 2100000, 643, 12567, 8208, 1],
            [2, 3, 127, 2200000, 2200000, 269, 6889361012, 511574024, 32],
             # A future unknown event must still be flagged, not silently accepted.
            [2, 4, 140, 2300000, 2300000, 269, 0, 0, 0],
        ]
        rows.extend({"partition": p, "missing": 0, "dropped": 0} for p in range(8))
        wire = "\n".join(map(json.dumps, [header, *rows])).encode() + b"\n"
        _, retained, coverage, invalid = read_session(io.BytesIO(wire))
        self.assertEqual([row[2] for row in retained if row[2] in (125, 126, 127)],
                         [125, 127])
        self.assertEqual(len(coverage), 8)
        self.assertEqual(invalid, 2)
        report = describe(read_session(io.BytesIO(wire)))
        self.assertIn("Audio writer #643", report)
        self.assertIn("Native FJCVTZS: 1 successful site-publication milestones", report)

    def test_schema_three_event_partition_contract(self):
        for partition, event in ((1, 125), (2, 127), (2, 137), (2, 138), (2, 139), (3, 77), (6, 111), (7, 93)):
            self.assertTrue(valid_event(3, partition, event))
        for partition, event in ((2, 125), (1, 126), (1, 127), (2, 126), (3, 126),
                                 (0, 127), (7, 125), (2, 140), (3, 78)):
            self.assertFalse(valid_event(3, partition, event))

    def test_v0322_guest_gpu_methods_are_distinct_from_board_events(self):
        self.assertTrue(valid_event(3, 2, 138))
        self.assertTrue(valid_event(3, 2, 139))
        self.assertFalse(valid_event(3, 3, 138))
        self.assertFalse(valid_event(3, 2, 140))
        self.assertFalse(valid_event(2, 2, 138))

    def test_schema_three_causal_chain_events(self):
        for kind in range(128, 137):
            self.assertTrue(valid_event(3, 2, kind))
            self.assertFalse(valid_event(3, 1, kind))
        report = self.summarize([
            (2, 130, 1, 1, 33, 201, (1 << 32), 0),
            (2, 128, 2, 2, 201, 800, 500, 100),
            (2, 129, 2, 2, 201, 50, 100, 50),
            (2, 131, 3, 3, 33, 77, (1 << 32) | 14, 0),
            (2, 131, 4, 4, 33, 77, (3 << 32) | 14, 0),
            (2, 131, 5, 5, 33, 77, (4 << 32) | 14, 0),
            (2, 131, 6, 6, 33, 77, (6 << 32) | 14, 1),
            (2, 132, 5, 6, 33, 77, (5 << 32) | 14, 1),
            (2, 133, 7, 7, 10, (8 << 32) | 9, 2, (1 << 32) | 31),
            (2, 133, 8, 8, 21, (8 << 32) | 9, 10, (2 << 32) | 32),
            (2, 133, 9, 9, 10, (8 << 32) | 9, 51, (3 << 32) | 32),
            (2, 134, 7, 9, 10, (8 << 32) | 9, 51, 1),
        ], schema=3)
        self.assertIn("Audio relay #201", report)
        self.assertIn("received=800, forwarded=500, discarded=200 bytes", report)
        self.assertIn("1 reached enqueue/dequeue/worker-end", report)
        self.assertIn("1 have request, service reply enqueue and selected-client receive", report)
        self.assertIn("2.00 ms on port-generation", report)

    def test_gpu_swap_to_android_mapping_schema(self):
        self.assertTrue(valid_event(3, 3, 75))
        self.assertTrue(valid_event(3, 3, 76))
        self.assertTrue(valid_event(3, 3, 77))
        self.assertFalse(valid_event(3, 3, 78))
        self.assertTrue(valid_event(3, 2, 135))
        self.assertTrue(valid_event(3, 2, 136))

    def test_old_schemas_still_reject_new_events(self):
        for schema, allowed in ((1, 99), (2, 121)):
            header = {"schema": schema, "clock": "monotonic_ns", "boot": 1, "origin": 1}
            rows = [[2, 1, allowed, 2, 2, 1, 0, 0, 0],
                    [2, 2, 127, 3, 3, 1, 0, 0, 0]]
            rows.extend({"partition": p, "missing": 0, "dropped": 0}
                        for p in range(6 if schema == 1 else 8))
            wire = "\n".join(map(json.dumps, [header, *rows])).encode() + b"\n"
            _, retained, _, invalid = read_session(io.BytesIO(wire))
            self.assertEqual(len(retained), 1)
            self.assertEqual(invalid, 1)

    def test_root_cause_evidence_and_missing_edges(self):
        rows = [
            (2, 100, 10, 10, 50, 7, 1, 1),
            (2, 101, 20, 20, 50, 1000, 800, 10),
            (2, 102, 20, 20, 50, 2, 0, 0),
            (2, 117, 20, 20, 50, 0, 1, 0),
            (2, 106, 21, 21, 50, 800, 0, 2),
            (6, 41, 10, 10, 7, 1, 7, 0),
            (2, 104, 30, 30, 7, 100, 1, 3),
            (2, 105, 30, 80, 7, 100, 3, 0),
            (2, 107, 35, 35, 7, 200, 100, 1),
            (2, 107, 60, 60, 9, 200, 0, 2),
        ]
        report = self.summarize(rows, schema=2)
        self.assertIn("rejected/short guest writes observed", report)
        self.assertIn("1 unique enqueue/dequeue joins", report)
        self.assertIn("MTLCompilerService #7", report)
        self.assertIn("frame-release dependencies unresolved", report)
        self.assertNotIn("rejected/short guest writes observed", self.summarize(
            [r for r in rows if r[1] != 102], schema=2))
        self.assertIn("0 unique enqueue/dequeue joins", self.summarize(rows[:-1], schema=2))
        self.assertIn("0 unique enqueue/dequeue joins", self.summarize(rows + [rows[-1]], schema=2))
        self.assertIn("no retained probe attachment", self.summarize([], schema=2))

    def test_coverage_audit_and_exact_writer(self):
        rows = [
            (2, 112, 10, 10, 50, 7, 200, 1),
            (6, 111, 10, 10, 7, 200, 300, 1),
            (6, 41, 10, 10, 8, 1, 7, 0),
            (1, 116, 20, 20, 301, 100, 10, 1), # unrelated worker
        ]
        r = self.summarize(rows, schema=2)
        self.assertIn("Root-cause coverage FAIL: audio writer #50 alias #200", r)
        self.assertIn("Metal compiler #8 has zero observed IPC message edges", r)
        self.assertIn("no validated scene-content-change measurement", r)
        rows += [(1, 116, 21, 21, 300, 100, 10, 1),
                 (1, 122, 22, 22, 50, 200, 300, 0)]
        self.assertIn("1 successful direct polls", self.summarize(rows, schema=3))
        rows += [(1, 122, 23, 23, 50, 200, 300, 3)]
        self.assertIn("failure statuses {3: 1}", self.summarize(rows, schema=3))

    def test_reserved_compiler_endpoint_is_not_readiness_proof(self):
        rows = [
            (6, 41, 10, 10, 8, 40, 7, 0),
            (2, 123, 11, 11, 101, 8, 40, 1234),
            (2, 124, 12, 12, 101, 8, 40, 1234),
            (2, 123, 13, 13, 102, 8, 40, 1234),
            (2, 124, 14, 14, 102, 8, 41, 1234), # exec changed
        ]
        r = self.summarize(rows, schema=3)
        self.assertIn("2 reserved inbound intents, 1 endpoint/image/port-lifetime matched terminal edges", r)
        self.assertIn("request/reply and readiness dependence not established", r)

    def test_audio_peer_lifecycle_requires_unique_complete_match(self):
        rate_frame = (48000 << 32) | 8
        rows = [
            (2, 118, 10, 10, 80, 50, 7, 8),
            (2, 121, 11, 11, 50, 48000, 2, 32),
            (1, 120, 15, 15, 90, 7, 8, rate_frame),
            (2, 119, 100, 100, 80, 45526544, 0, 50),
        ]
        self.assertIn("1 unique complete peer lifecycles", self.summarize(rows, schema=2))
        self.assertIn("0 unique complete peer lifecycles", self.summarize(rows[:-1], schema=2))
        self.assertIn("0 unique complete peer lifecycles", self.summarize(
            rows + [(1, 120, 20, 20, 91, 7, 8, rate_frame)], schema=2))
        self.assertIn("0 unique complete peer lifecycles", self.summarize(
            rows[:2] + [(1, 120, 15, 15, 90, 7, 8, rate_frame + 4)] + rows[-1:], schema=2))
        self.assertIn("0 unique complete peer lifecycles", self.summarize(
            rows[:2] + [(1, 120, 15, 15, 90, 7, 0, rate_frame)] + rows[-1:], schema=2))

    def test_v014_sanitized_audio_accounting(self):
        # Exact aggregate observations from the documented v0.3.14 capture.
        sent, read, trim, written, pad_frame = 45526544, 45472000, 54528, 46902400, 8
        self.assertEqual(sent - 16, read + trim)
        self.assertEqual((written - read) // pad_frame, 149 * 1200)
        report = self.summarize([
            (2, 96, 100, 100, 7, 9, sent, 0),
            (1, 97, 101, 101, 8, 2, read, written),
            (1, 97, 101, 101, 8, 3, trim, 0),
        ], schema=2)
        self.assertIn("sent incl headers=45526544/0", report)
        self.assertIn("no retained probe attachment", report)

    def test_overlapping_wait_attribution(self):
        report = self.summarize([
            (4, 81, 25, 25, 1, 1, 0, 0), (4, 81, 425, 425, 1, 2, 0, 0),
            (2, 99, 5, 225, 7, 42, 14, 65536 | (6 << 8) | 1),
            (2, 99, 260, 520, 8, 44, 15, (5 << 8) | 4),
            (2, 99, 425, 600, 8, 45, 16, (5 << 8) | 4)], schema=2)
        self.assertIn("compositor or board #7 leader #14 Mach IPC 200.0 ms", report)
        self.assertIn("WebKit #8 worker #15 thread synchronization 165.0 ms", report)
        self.assertNotIn("worker #16", report)

    def test_gameplay_windows_and_audio(self):
        report = self.summarize([
            (0, 12, 10, 10, 0, 1, 1, 0), (0, 12, 20, 20, 0, 2, 1, 0),
            (4, 81, 25, 25, 1, 1, 0, 0), (4, 81, 125, 125, 1, 2, 0, 0),
            (4, 81, 226, 226, 1, 3, 0, 0), (2, 96, 228, 228, 1, 5, 384, 80000),
            (1, 97, 234, 234, 2, 5, 1, 0), (1, 97, 250, 250, 2, 3, 0, 4),
            (2, 98, 20025, 20025, 1, 0, 0, 1)], schema=2)
        for expected in ("1 gaps >100 ms", "overflow bytes/pending=384/80000",
                         "underrun delta/ahead frames=1/0", "trim bytes/suppressed=0/4",
                         "1 sampled FJCVTZS"):
            self.assertIn(expected, report)
        self.assertNotIn("invalid rows", report)

    def test_jit_patch_milestones(self):
        report = self.summarize([
            (6, 41, 1, 1, 11, 1, 5, 0),
            (2, 94, 50, 50, 11, 0, 1, 16384),
            (2, 94, 100, 100, 11, 1, 0xd65f0fff, 0xd65f03c0),
            (2, 94, 200, 200, 11, 16, 0xd73f0e1e, 0xd63f0000),
        ], schema=2)
        self.assertIn("JIT PAuth #11: at least 16 branch/return patches", report)
        self.assertIn("1 retained verified alias enrollments", report)
        self.assertNotIn("invalid rows", report)

    def test_jit_lifecycle(self):
        report = self.summarize([
            (2, 95, 10, 10, 11, 1, 1, 4),
            (2, 95, 11, 11, 11, 0x313000000, 0x10000, 1),
            (2, 95, 12, 12, 11, 0x313004000, 0x8000, 2 | (7 << 8) | (7 << 12)),
            (2, 95, 13, 13, 11, 1, 3, 3),
            (2, 95, 14, 14, 11, 0x313004100, 1, 6 | (2 << 8)),
            (2, 95, 15, 15, 11, 0x313004000, 0x8000, 9 | (5 << 8) | (1 << 11)),
        ], schema=2)
        self.assertIn("requested=1, effective=1", report)
        self.assertIn("origins=1, shared candidates=1, protection activations=1", report)
        self.assertIn("tracker state 2", report)
        self.assertIn("prot=5, shared=True", report)

    def test_jit_maximum_protection_evidence(self):
        report = self.summarize([
            (2, 95, 10, 10, 11, 0x313004000, 0x8000,
             12 | (5 << 8) | (7 << 12) | (7 << 16)),
            (2, 95, 11, 11, 11, 421, 1, 15),
            (2, 95, 12, 12, 11, 0x313104000, 0x8000,
             13 | (3 << 8) | (7 << 12) | (7 << 16) | (2 << 24)),
        ], schema=2)
        self.assertIn("JIT maximum #11: applied", report)
        self.assertIn("requested=5, current=7, previous maximum=7", report)
        self.assertIn("pair generation 421", report)
        self.assertIn("JIT maximum #11: rejected", report)
        self.assertIn("reason=2", report)

    def test_isa_samples_distinguish_class_thread_and_unknown(self):
        report = self.summarize([
            (6, 41, 1, 1, 11, 1, 5, 0),
            (2, 92, 100, 101, 11, 0x180001234, (1 << 32) | 0x1e7e0020, 2000),
            (2, 92, 102, 103, 11, 0x180001234, (1 << 32) | 0x1e7e0020, 3000),
            (2, 92, 105, 106, 11, 0x400001234, 0x9ac03000, -1),
            (2, 92, 107, 108, 11, 0x400001238, 0x12345678, 0),
            (7, 93, 99, 99, 11, 10, 5, 0),
            (7, 93, 200, 200, 11, 17, 8, 0),
        ], schema=2)
        self.assertIn("WebKit main: FJCVTZS, 2 samples (~8,192 attempts)", report)
        self.assertIn("0.005 ms sampled CPU (2/2 timed)", report)
        self.assertIn("WebKit worker: PACGA", report)
        self.assertIn("CPU timing unavailable", report)
        self.assertIn("unclassified 0x12345678", report)
        self.assertIn("top PC 0x180001234", report)
        self.assertIn("0.070 s user, 0.030 s kernel", report)
        self.assertIn("excluding signal delivery/return", report)
        self.assertNotIn("invalid rows", report)

    def test_join_queue_by_peer_process_and_sequence(self):
        report = self.summarize([
            (2, 41, 1, 1, 11, 1, 1, 0),
            (3, 60, 2, 2, 22, 43, 0, 0),
            (3, 61, 3, 3, 23, 22, 11, 0),
            (3, 62, 4, 4, 24, 23, 22, 0),
            (3, 71, 5, 5, 24, 1, 0, 0),
            (3, 64, 96, 96, 24, 1, 14 * MS, 90 * MS),
            (3, 64, 100, 100, 24, 2, 0, 0),
            (3, 69, 101, 101, 22, 1, 1, 0),
            (4, 85, 5, 5, 33, 0, 43, 0),
            (4, 80, 103, 103, 33, 1, 0, 0),
            (4, 81, 170, 170, 33, 1, 0, 0),
        ])
        self.assertIn("1 matched by queue and command sequence", report)
        self.assertIn("76.00 ms", report)
        self.assertIn("67.0 ms from Android receive to apply", report)
        self.assertNotIn("renderer unverified", report)

    def test_relay_peer_has_distinct_process_identity(self):
        rows = [(6, 60, 2, 2, 22, 43, 0, 0), (6, 85, 5, 5, 33, 0, 44, 0)]
        for seq, at in enumerate((100, 116, 132), 1):
            rows.extend([
                (3, 69, at, at, 22, seq, 1, 0),
                (4, 80, at + 1, at + 1, 33, seq, 0, 0),
                (4, 81, at + 2, at + 2, 33, seq, 0, 0),
            ])
        report = self.summarize(rows, schema=2)
        self.assertIn("Inferred relay joins: 3 received and 3 applied", report)
        self.assertNotIn("Direct relay joins", report)
        rows.append((3, 69, 116, 116, 23, 2, 1, 0))
        self.assertNotIn("Inferred relay joins", self.summarize(rows, schema=2))

    def test_compositor_queue_is_visible_with_separate_role(self):
        rows = [(6, 41, 1, 1, 11, 1, 6, 0), (6, 61, 2, 2, 23, 22, 11, 0),
                (6, 62, 3, 3, 24, 23, 22, 0)]
        for seq, at in enumerate((5, 20, 35, 235, 250, 265), 1):
            rows.extend([
                (3, 71, at, at, 24, seq, 0, 0),
                (3, 64, at + 4, at + 4, 24, seq, (at + 1) * MS, (at + 3) * MS),
            ])
        report = self.summarize(rows, schema=2)
        self.assertIn("Queue 24, compositor or board #11: 6 observed submissions", report)
        self.assertNotIn("had a 200.0 ms gap", report)
        self.assertIn("Selected renderer unverified", report)
        rows.extend([
            (6, 60, 2, 2, 22, 43, 0, 0),
            (6, 85, 5, 5, 33, 0, 43, 0),
            (3, 69, 37, 37, 22, 1, 1, 0),
            (3, 69, 236, 236, 22, 2, 1, 0),
            (4, 80, 38, 38, 33, 1, 0, 0),
            (4, 80, 237, 237, 33, 2, 0, 0),
        ])
        report = self.summarize(rows, schema=2)
        self.assertIn("Queue 24 (compositor or board #11) had a 200.0 ms gap", report)
        self.assertIn("A matched display frame gap", report)

    def test_schema_two_joins_protected_mappings_to_rolling_tail(self):
        report = self.summarize([
            (6, 41, 1, 1, 11, 1, 1, 0),
            (6, 61, 3, 3, 23, 22, 11, 0),
            (6, 62, 4, 4, 24, 23, 22, 0),
            (3, 71, 5000, 5000, 24, 533, 0, 0),
            (3, 64, 5015, 5015, 24, 533, 5002 * MS, 5014 * MS),
            (7, 87, 4000, 5001, 11, 4303, 200, 4 * MS),
            (7, 87, 4000, 5001, 22, 69, 15, 400 * MS),
        ], schema=2)
        self.assertIn("1 matched by queue and command sequence", report)
        self.assertIn("page rewrite: 200 samples, max 4.00 ms", report)
        self.assertIn("maximum inter-event gap 400.00 ms", report)
        self.assertNotIn("Snapshot incomplete", report)

    def test_diagnostic_phase_markers_and_available_hardware(self):
        report = self.summarize([
            (0, 10, 50, 50, 0, 0, 0, 0),
            (0, 13, 60, 60, 1, 0, 1, 0),
            (0, 13, 60, 60, 2, 0, 0, 0),
            (0, 12, 1000, 1000, 0, 1, 1, 0),
            (4, 81, 1500, 1500, 1, 1, 0, 0),
            (0, 12, 3500, 3500, 0, 2, 1, 0),
            (7, 36, 3800, 3800, 1, 0, 305000000, 0),
            (0, 12, 4000, 4000, 0, 1, 2, 0),
        ], schema=2)
        self.assertIn("Tiny Town loading (1): 1.00–3.50 s, 2.50 s; 1 applied frames", report)
        self.assertIn("No playable marker was recorded", report)
        self.assertIn("GPU busy window source: unavailable", report)
        self.assertIn("GPU clocks: 305.0–305.0 MHz", report)
        self.assertNotIn("GPU busy samples", report)

    def test_thread_io_and_gpu_queue_are_distinct(self):
        report = self.summarize([
            (6, 41, 2, 2, 11, 1, 1, 0),
            (7, 32, 100, 100, 11, 10, 0, 4),
            (7, 33, 100, 100, 11, 1000000, 1000000, 1),
            (7, 34, 100, 100, 11, 400, 700, 0),
            (0, 13, 100, 100, 2, 0, 1, 0),
            (7, 36, 110, 110, 2, 0, 25, 100),
            (2, 52, 150, 350, 11, 20, 6, 15 * MS),
            (5, 53, 400, 450, 11, 11, 2 * MS, 1),
            (3, 74, 500, 500, 30, 170, 13, 0),
            (7, 32, 1100, 1100, 11, 87, 0, 7),
            (7, 33, 1100, 1100, 11, 771000000, 31000000, 9),
            (7, 34, 1100, 1100, 11, 1600, 800, 0),
        ], schema=2)
        self.assertIn("main-thread CPU: 0.770 s", report)
        self.assertIn("main-thread runnable wait: 0.030 s", report)
        self.assertIn("Mach IPC: 50.00 ms wall, 2.00 ms CPU", report)
        self.assertIn("process storage #11: 1200 bytes read/received", report)
        self.assertIn("GPU busy samples (KGSL driver windows): p95 25.00%", report)
        self.assertIn("peak 170/13 bytes across sampled queues", report)

    def test_vulkan_report_budget_fallback_and_surface_pool_stay_separate(self):
        mib = 2**20
        report = self.summarize([
            (0, 12, 4, 4, 0, 1, 1, 0),
            (7, 91, 10, 10, 22, 1, 0, 0),
            (7, 88, 10, 10, 22, 0, 32*mib, 128*mib),
            (7, 88, 10, 10, 22, 1, 16*mib, 64*mib),
            (7, 89, 10, 10, 1024*mib, 23*mib, 4*mib, 5),
            (7, 90, 10, 10, 0, 27*mib, 0, 0),
            (7, 91, 50, 50, 22, 2, 1, 0),
            (7, 88, 50, 50, 22, 0, 72*mib, 154*mib),
            (7, 89, 50, 50, 1024*mib, 41*mib, 0, 4),
            (7, 90, 50, 50, 0, 45*mib, 0, 0),
            (0, 12, 60, 60, 0, 2, 1, 0),
        ], schema=2)
        self.assertIn("Vulkan driver allocation report, host 22: 48.0–48.0 MiB", report)
        self.assertIn("Vulkan heap budget estimate, host 22: 72.0–72.0 MiB", report)
        self.assertIn("Shared surface pool: 23.0–41.0 MiB", report)
        self.assertIn("final sample: 45.0 MiB", report)
        self.assertIn("1 dropped/unknown allocation events", report)
        self.assertIn("Tiny Town loading", report)

    def test_missing_peer_does_not_claim_renderer_or_content_cadence(self):
        report = self.summarize([
            (3, 61, 3, 3, 23, 22, 0, 0),
            (3, 62, 4, 4, 24, 23, 22, 0),
            (3, 64, 96, 96, 24, 1, 14 * MS, 90 * MS),
            (4, 80, 103, 103, 33, 1, 0, 0),
        ])
        self.assertIn("Selected renderer unverified", report)
        self.assertIn("no visible-content cadence signal", report)
        self.assertNotIn("command execution interval", report)

    def test_sparse_submissions_and_drained_queue(self):
        rows = [(2, 41, 1, 1, 11, 1, 1, 0), (3, 61, 2, 2, 23, 22, 11, 0),
                (3, 62, 3, 3, 24, 23, 22, 0)]
        for seq, at in enumerate((5, 20, 35, 235, 250, 265)):
            rows.append((3, 63, at, at, 24, seq + 1, 0, 0))
            rows.append((3, 64, at + 4, at + 4, 24, seq + 1, 0, 0))
        self.assertIn("had a 200.0 ms gap", self.summarize(rows))


if __name__ == "__main__":
    unittest.main()
