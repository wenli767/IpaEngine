"""Strict v0.14.1 staged path and v0.14 upstream blob provenance gate."""
from pathlib import Path
import re
import subprocess

PIN = "80bc3041164a58d7b3b6eb9b5d65a943c41d2015"

# Legacy experiments are retained as reference on this isolated development
# branch but must NEVER enter the staged source or APK.
EXPECTED_EXCLUDED = {
    "app/src/dev/idroid/panel/AudioCatchUp.java",
    "app/src/dev/idroid/panel/Gpu.java",
    "gpu/host/display_out.hpp",
    "gpu/host/gpu-host.cpp",
    "gpu/host/ipa_gpu_memory.h",
    "gpu/host/ipa_gpu_memory_ledger.h",
    "gpu/host/ipa_gpu_memory_probe.h",
    "gpu/host/ipa_perf_gpu.h",
    "gpu/host/vulkan_shim.c",
    "gpu/host/vulkan_shim.map",
    "kernel/iosurface.cpp",
    "tools/fwprep/ipa_daemon_test.go",
}

def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()

def paths():
    return {line.strip() for line in
            Path("tools/overlay/v0141-allowlist.txt").read_text().splitlines()
            if line.strip() and not line.startswith("#")}

def blobs_at(rev):
    result = {}
    for entry in git("-C", "upstream/idroid", "ls-tree", "-r", rev).splitlines():
        meta, name = entry.split("\t", 1)
        if meta.split()[1] == "blob":
            result[name] = meta.split()[2]
    return result

pin = git("-C", "upstream/idroid", "rev-parse", "HEAD")
if pin != PIN or git("rev-parse", ":upstream/idroid") != PIN:
    raise SystemExit("v0.14.1: require exact upstream v0.14.0 submodule gitlink and checkout")

want = paths()
actual = set()
for src in Path("overlay").rglob("*"):
    if src.is_symlink():
        raise SystemExit(f"v0.14.1: unexpected symlink: {src}")
    if not src.is_file():
        continue
    rel = src.relative_to("overlay").as_posix()
    actual.add(rel)
    if re.search(rb"^(?:<{7}|>{7}|\|{7})(?: |$)|^={7}$", src.read_bytes(), re.M):
        raise SystemExit(f"v0.14.1: unresolved merge marker in {rel}")

missing = want - actual
unreviewed = actual - want - EXPECTED_EXCLUDED
unexpected_excluded = EXPECTED_EXCLUDED - (actual - want)
if missing or unreviewed or unexpected_excluded:
    raise SystemExit(f"v0.14.1: manifest mismatch: missing={sorted(missing)} "
                     f"unreviewed={sorted(unreviewed)} "
                     f"excluded-changed={sorted(unexpected_excluded)}")

locked = {}
for line in Path("overlay.lock").read_text().splitlines():
    if not line.strip() or line.startswith("#"):
        continue
    k, v = line.split("\t")
    if k in locked:
        raise SystemExit(f"v0.14.1: duplicate lock path {k}")
    locked[k] = v

if locked.get("base") != PIN:
    raise SystemExit("v0.14.1: legacy overlay lock base is not pinned v0.14")
blobs = blobs_at(PIN)
expected = {"base": PIN}
expected.update({p: blobs[p] for p in want if p in blobs})
if locked != expected:
    raise SystemExit("v0.14.1: missing/stale/new upstream blob lock entries: "
                     + str(sorted(set(locked) ^ set(expected))) )
print(f"v0.14.1: {len(want)} allowlisted files, "
      f"{len(expected)-1} v0.14 blob locks, "
      f"{len(EXPECTED_EXCLUDED)} excluded legacy inputs")
