#!/usr/bin/env python3
"""Selective, manifest-guarded v0.14.1 staging from exact upstream iDroid v0.14.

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


# Explicit reviewed resolutions of the only overlapping v0.13-fork / v0.14 hunks.
# Changes in any other hunk or different number of conflicts fail closed.
EXPECTED = {
    "app/src/dev/idroid/panel/AudioLink.java": 1,
    "app/src/dev/idroid/panel/Device.java": 2,
    "app/src/dev/idroid/panel/Gpu.java": 1,
    "app/src/dev/idroid/panel/Kernel.java": 3,
    "app/src/dev/idroid/panel/MainActivity.java": 4,
    "gpu/host/gpu-host.cpp": 1,
    "kernel/bsd.cpp": 1,
    "kernel/codesign.cpp": 1,
    "tools/fwprep/launchd.go": 2,
}

def resolve_known_hunk(path, i, upstream, base, fork):
    # Guard each resolution by the actual conflicting operations, not a line number.
    def require(*terms):
        if not all(x in upstream + "\n" + fork for x in terms):
            raise ValueError(f"unexpected conflict content: {path} hunk {i}")
    if path.endswith("/AudioLink.java"):
        require("applyFocusGain(track)", "writeFully(probe")
        return upstream.replace("writeFully(track, pcm, buf, usable)",
                                "writeFully(probe, track, pcm, buf, usable)")
    if path.endswith("/Device.java"):
        if i == 0:
            require("shortSide = Math.min", "longSide = Math.max")
            return ""  # Already declared jointly immediately before this hunk in the fork.
        require("boolean prefer2x", "fitted ? 0 : navigation")
        return upstream.replace("shortSide, longSide, navigation, immersive);",
                                "shortSide, longSide, fitted ? 0 : navigation, !fitted && immersive, fitted);")
    if path.endswith("/Gpu.java"):
        require("Device.VISION", "displayForAttempt", "if (!quiet)")
        return upstream.replace("cmd.addAll(hostFlags(home));",
                                "if (!quiet) cmd.addAll(hostFlags(home));")
    if path.endswith("/Kernel.java"):
        if i == 0:
            require("Device.VISION", "PadKeys.boot(cmd)")
            # Preserve v0.14's Vision input rules; standard Android keyboard remains.
            return upstream
        if i == 1:
            require("PerformanceCapture.duration", "GuestFiles.install", "Device.VISION")
            # Keep v0.14 Vision staging semantics and the fork's measured/error-aware prep.
            return fork.replace("                GuestFiles.install(c, root, camera, packages, islandFill, lockScreen);",
                                "                if (device != Device.VISION)\n                    GuestFiles.install(c, root, camera, packages, islandFill, lockScreen);")
        require("root.names.gz", "SendActivity.PARTS")
        return """        for (String name : new String[] {"root", "root.new", "root.names.gz", "root.names.idx",
                "firmware", "pending-shares", SendActivity.PARTS, "mac-apps.new"}) {
"""
    if path.endswith("/MainActivity.java"):
        if i == 0:
            require("visionKeyboard.close()", "pad.collapse()")
            return upstream + fork
        if i == 1:
            require("!vision", "!appMode", "homeGesture")
            return """                        fromEdge = !mac && !vision && !appMode(Device.current(MainActivity.this))
                                && (left || rightForIos || rightForHome);
                        homeGesture = !mac && !vision && !appMode(Device.current(MainActivity.this))
                                && rightForHome;
"""
        if i == 2:
            require("visionKeyboard.close()", "asks.stop()", "turn.stop()")
            return upstream + fork
        require("syncMic(", "syncPerformanceMarker(")
        # Preserve 0.14's live mic lifecycle and our diagnostic marker.
        return """            runOnUiThread(() -> {
                if (link == startLink) syncPerformanceMarker(isInPictureInPictureMode());
            });
""" + upstream
    if path == "gpu/host/gpu-host.cpp":
        require("hidden_declined", "perf.finish")
        return upstream + fork
    if path == "kernel/bsd.cpp":
        require("reset_volume_uuid_cache_after_fork", "lazy::after_fork")
        return upstream + fork
    if path == "kernel/codesign.cpp":
        require('"identity.h"', '"lazy.h"')
        return upstream + fork
    if path == "tools/fwprep/launchd.go":
        if i == 0:
            require("pruneSystemJobs", "pruneBoardMode")
            return upstream + fork[fork.index("\tif appMode(root) {"):]
        require('"vision"', '"keyboard-services"')
        return upstream + fork
    raise ValueError(f"unreviewed conflict {path} hunk {i}")


def resolve_reviewed(path, content):
    import re
    pattern = re.compile(r"(?ms)^<<<<<<< [^\n]*\n(.*?)^\|\|\|\|\|\|\|[^\n]*\n(.*?)^=======\n(.*?)^>>>>>>> [^\n]*\n")
    hits = list(pattern.finditer(content))
    if path not in EXPECTED or len(hits) != EXPECTED[path]:
        raise ValueError(f"unreviewed conflict count: {path} got {len(hits)}")
    idx = 0
    def replacement(match):
        nonlocal idx
        result = resolve_known_hunk(path, idx, match.group(1), match.group(2), match.group(3))
        idx += 1
        return result
    resolved = pattern.sub(replacement, content)
    if "<<<<<<<" in resolved or ">>>>>>>" in resolved:
        raise ValueError(f"unresolved markers: {path}")
    return resolved

tree = Path(sys.argv[1])
allowfile = Path("tools/overlay/v0141-allowlist.txt")
allow = {line.strip() for line in allowfile.read_text().splitlines()
         if line.strip() and not line.startswith("#")}
if not allow:
    raise SystemExit("port-v0141.py: empty source allowlist")
pin = git("rev-parse", "HEAD").decode().strip()
if pin != NEW:
    raise SystemExit("port-v0141.py: requires exactly pinned iDroid v0.14.0")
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
        if rel not in allow:
            continue  # Legacy v0.13 experimental source is never staged.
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
            try:
                resolved = resolve_reviewed(rel, merged.stdout.decode("utf-8"))
            except (ValueError, UnicodeDecodeError) as e:
                fail.append(f"{rel}: {e}")
                continue
            dst.write_text(resolved)
            counts["rebased"] += 1
            print(f"port-v0141.py: reviewed {rel} ({merged.returncode} overlapping hunks)")
            continue
        dst.write_bytes(merged.stdout)
        counts["rebased"] += 1
# v0.14 changed the local display-scale parameter from saving to prefer2x.
# The fork's extra fitted-layout overload survives the clean three-way merge,
# so normalize its parameter spelling across the staged Java class.
phone = tree / "app/src/dev/idroid/panel/PhoneDisplay.java"
if phone.is_file():
    import re
    body = phone.read_text()
    if "saving" in body:
        adjusted = re.sub(r"\bsaving\b", "prefer2x", body)
        if adjusted == body or "boolean prefer2x" not in adjusted:
            fail.append("PhoneDisplay.java: unreviewed display-scale ABI")
        else:
            phone.write_text(adjusted)
            print("port-v0141.py: reconciled PhoneDisplay prefer2x overload")

if fail:
    print(f"port-v0141.py: {len(fail)} conflicts; refusing stale source overrides:\n" +
          "\n".join("  " + item for item in fail), file=sys.stderr)
    raise SystemExit(1)
if sum(counts.values()) != len(allow):
    raise SystemExit(f"port-v0141.py: expected {len(allow)} selected files, staged {sum(counts.values())}")
print(f"port-v0141.py: staged only {len(allow)} selected paths onto pinned v0.14: {counts}")
