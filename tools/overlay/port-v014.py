#!/usr/bin/env python3
"""Deterministic three-way rebase of existing IPAEngine overrides onto pinned iDroid 0.14.

The original v0.13 files and fork edits stay intact in the repository. Staging uses
merge-file on (v0.14 upstream, v0.13 upstream, fork override), preserving non-conflicting
new upstream code. Any true conflict aborts, rather than silently favoring an old
renderer, outdated kernel API, or missing instrumentation.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

OLD = "4303b0f16d2c339d9c2df44ad9711fa0fa5d4673"
NEW = "80bc3041164a58d7b3b6eb9b5d65a943c41d2015"

def git(*args):
    return subprocess.check_output(["git", "-C", "upstream/idroid", *args])

tree = Path(sys.argv[1])
pin = git("rev-parse", "HEAD").decode().strip()
if pin != NEW:
    raise SystemExit("port-v014.py: requires exactly pinned iDroid v0.14.0")
counts = {"new": 0, "identical": 0, "rebased": 0}
fail = []
with tempfile.TemporaryDirectory(prefix="ipa-v014-") as tmp:
    temp = Path(tmp)
    old_paths = set(git("ls-tree", "-r", "--name-only", OLD).decode().splitlines())
    new_paths = set(git("ls-tree", "-r", "--name-only", NEW).decode().splitlines())
    for src in sorted(Path("overlay").rglob("*")):
        if not src.is_file():
            continue
        rel = src.relative_to("overlay").as_posix()
        dst = tree / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        if rel not in old_paths:
            if rel in new_paths:
                fail.append(f"{rel}: upstream newly owns this formerly fork-only path")
                continue
            dst.write_bytes(src.read_bytes())
            counts["new"] += 1
            continue
        if rel not in new_paths:
            fail.append(f"{rel}: source removed upstream; manual API port required")
            continue
        base = git("show", f"{OLD}:{rel}")
        upstream = dst.read_bytes()
        if upstream == base:
            dst.write_bytes(src.read_bytes())
            counts["identical"] += 1
            continue
        a, b = temp / "new", temp / "base"
        a.write_bytes(upstream)
        b.write_bytes(base)
        merged = subprocess.run(["git", "merge-file", "-p", "--diff3", str(a), str(b), str(src)],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if merged.returncode != 0:
            fail.append(f"{rel}: merge-file conflict (status {merged.returncode})")
            lines = merged.stdout.decode("utf-8", errors="replace").splitlines()
            spans = []
            for i, line in enumerate(lines):
                if line.startswith("<<<<<<< "):
                    j = next((k for k in range(i+1, len(lines)) if lines[k].startswith(">>>>>>> ")), len(lines)-1)
                    spans.append("\\n".join(f"{q+1}: {lines[q]}" for q in range(max(0,i-4), min(len(lines),j+5))))
            print(f"CONFLICT {rel} ({len(spans)} hunks)\\n" +
                  "\\n--- HUNK ---\\n".join(spans)[:12500], file=sys.stderr)
            continue
        dst.write_bytes(merged.stdout)
        counts["rebased"] += 1
if fail:
    print(f"port-v014.py: {len(fail)} conflicts; refusing stale source overrides:\n" +
          "\n".join("  " + item for item in fail), file=sys.stderr)
    raise SystemExit(1)
print(f"port-v014.py: merged onto v0.14: {counts}")
