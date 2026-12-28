# SPDX-License-Identifier: GPL-3.0-or-later
import io
import json
import unittest

from report import MS, describe, read_session


class ReportTest(unittest.TestCase):
    def summarize(self, rows, schema=1):
        lines = [{"schema": schema, "clock": "monotonic_ns", "boot": 1,
                  "origin": 1 * MS, "cpu_ticks_per_second": 100}]
        lines.extend([part, seq, event, begin * MS, end * MS, source, a, b, c]
                     for seq, (part, event, begin, end, source, a, b, c) in enumerate(rows, 1))
        lines.extend({"partition": part, "missing": 0, "dropped": 0} for part in range(6 if schema == 1 else 8))
        return describe(read_session(io.BytesIO("\n".join(map(json.dumps, lines)).encode())))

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
