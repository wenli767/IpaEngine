#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only audit of actual staged v0.14 code against pinned upstream."""
from difflib import SequenceMatcher
from hashlib import sha256
from pathlib import Path
import subprocess
import sys

tree = Path(sys.argv[1])
pin = "80bc3041164a58d7b3b6eb9b5d65a943c41d2015"
paths = (
    "kernel/main.cpp", "kernel/log.cpp", "kernel/proc.cpp",
    "kernel/signals.cpp", "kernel/loader.cpp", "kernel/memobj.cpp",
    "kernel/vm.cpp", "kernel/isa_compat.cpp", "kernel/entry.S"
)
out = []
for rel in paths:
    stage = tree / rel
    if not stage.is_file():
        raise SystemExit(f"missing staged native path: {rel}")
    source = subprocess.check_output(["git", "-C", "upstream/idroid",
                                      "show", f"{pin}:{rel}"])
    actual = stage.read_bytes()
    upstream = source.decode().splitlines()
    staged = actual.decode().splitlines()
    hunks = [(i, j, k, l, tag) for tag, i, j, k, l in
             SequenceMatcher(a=upstream, b=staged, autojunk=False).get_opcodes()
             if tag != "equal"]
    out.append(f"{rel}: staged_sha256={sha256(actual).hexdigest()} "
               f"upstream_sha256={sha256(source).hexdigest()} "
               f"changed_hunks={len(hunks)}\n")
    for i, j, k, l, tag in hunks:
        out.append(f"  {tag} upstream L{i+1}-{j}, staged L{k+1}-{l}\n")
report = "".join(out)
Path("out").mkdir(exist_ok=True)
Path("out/crash-provenance.txt").write_text(report)
print(report[:15000])
print("Crash port audit is source provenance only; no faulting PC or causal "
      "incompatibility is inferred from the number of differences.")
