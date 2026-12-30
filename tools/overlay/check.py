"""Check the frozen override inputs and exact v0.14 migration ancestry."""
from pathlib import Path
import re
import subprocess

OLD = "4303b0f16d2c339d9c2df44ad9711fa0fa5d4673"
NEW = "80bc3041164a58d7b3b6eb9b5d65a943c41d2015"

def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()

pin = git("-C", "upstream/idroid", "rev-parse", "HEAD")
if git("rev-parse", ":upstream/idroid") != pin:
    raise SystemExit("Submodule checkout differs from the staged gitlink")
locked = {}
for line in Path("overlay.lock").read_text().splitlines():
    if not line.strip() or line.startswith("#"):
        continue
    path, sha = line.split("\t")
    if path in locked:
        raise SystemExit(f"Duplicate lock entry: {path}")
    locked[path] = sha
base = locked.get("base")
if base != pin and (base, pin) != (OLD, NEW):
    raise SystemExit(f"Unreviewed upstream migration {base} -> {pin}")

def blobs_at(rev):
    out = {}
    for entry in git("-C", "upstream/idroid", "ls-tree", "-r", rev).splitlines():
        meta, path = entry.split("\t", 1)
        out[path] = meta.split()[2]
    return out

base_blobs = blobs_at(base)
current_blobs = blobs_at(pin)
expected = {"base": base}
for file in Path("overlay").rglob("*"):
    if file.is_symlink():
        raise SystemExit(f"Unexpected overlay symlink: {file}")
    if not file.is_file():
        continue
    path = file.relative_to("overlay").as_posix()
    if path in base_blobs:
        expected[path] = base_blobs[path]
    elif path in current_blobs:
        raise SystemExit(f"New upstream collision: {path}")
    if re.search(rb"^(?:<{7}|>{7}|\|{7})(?: |$)|^={7}$", file.read_bytes(), re.M):
        raise SystemExit(f"Unresolved merge: {path}")
bad = sorted(p for p in expected.keys() | locked.keys() if expected.get(p) != locked.get(p))
if bad:
    raise SystemExit("Stale or missing override lock: " + ", ".join(bad))
print(f"check.py: pinned input {base[:12]}, target {pin[:12]}, {len(expected)-1} overrides")
