#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify same Share Logs ZIP accepts child crash incident 125, no second recorder."""
import io
from pathlib import Path
import sys
import tempfile
import zipfile

from report import read_session


def main(path: str) -> None:
    data = Path(path).read_text()
    header, rows, coverage, invalid = read_session(io.StringIO(data))
    assert header["schema"] == 3 and not invalid
    assert len(rows) == 1 and rows[0][0] == 5 and rows[0][2] == 125
    assert (rows[0][5], rows[0][6], rows[0][7], rows[0][8]) == (
        71, 83, 4096, 8192)
    assert coverage[5]["dropped"] == 0

    with tempfile.TemporaryDirectory() as directory:
        name = Path(directory) / "single-share-logs.zip"
        with zipfile.ZipFile(name, "w", compression=zipfile.ZIP_DEFLATED) as z:
            z.writestr("performance-current.jsonl", data)
            z.writestr("ikernel.log", "ikernel: child crash context guest-pid 49 host-pid 123 "
                       "image 83 state 5 signal 11 code 2 pc 0x1000 lr 0x0 "
                       "sp 0x0 addr 0x2000 tid 111 dropped 0\n")
        with zipfile.ZipFile(name) as z:
            assert z.testzip() is None
            assert set(z.namelist()) == {"performance-current.jsonl", "ikernel.log"}
            _, restored, _, bad = read_session(
                io.StringIO(z.read("performance-current.jsonl").decode("utf-8")))
            assert restored == rows and bad == 0
            log = z.read("ikernel.log").decode("utf-8")
            assert "guest-pid 49" in log and "state 5 signal 11" in log

    # The existing schema still rejects unknown event IDs after our extension.
    rejected = data + "[5,2,126,200,200,71,83,4096,8192]\n"
    _, rows, _, bad = read_session(io.StringIO(rejected))
    assert len(rows) == 1 and bad == 1
    print("crash export: SIGSEGV native fixture, event 125 and ZIP readback verified")


if __name__ == "__main__":
    main(sys.argv[1])
