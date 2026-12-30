#!/usr/bin/env python3
"""Static safety/provenance checks against the actual staged v0.14.1 source."""
from pathlib import Path
import subprocess
import sys

tree = Path(sys.argv[1])
upstream = "upstream/idroid"
pin = "80bc3041164a58d7b3b6eb9b5d65a943c41d2015"
def upstream_bytes(rel):
    return subprocess.check_output(["git", "-C", upstream, "show", f"{pin}:{rel}"])

def assert_stock(rel):
    actual = (tree / rel).read_bytes()
    expected = upstream_bytes(rel)
    if actual != expected:
        raise SystemExit(f"v0.14.1: unauthorized departure from v0.14 upstream: {rel}")

for rel in ("gpu/host/gpu-host.cpp",
            "gpu/host/display_out.hpp",
            "gpu/host/vulkan_shim.c",
            "gpu/host/vulkan_shim.map",
            "kernel/iosurface.cpp"):
    assert_stock(rel)

# Stage's package/authority renaming legitimately changes stock Java string
# literals, so require these files to be excluded from IPAEngine override input,
# rather than comparing them byte-for-byte to the unrenamed upstream tree.
selected = set(Path("tools/overlay/v0141-allowlist.txt").read_text().splitlines())
for rel in ("app/src/dev/idroid/panel/Gpu.java",):
    if rel in selected:
        raise SystemExit(f"v0.14.1: old fork Java override unexpectedly selected: {rel}")

# The stock AudioCatchUp algorithm is unchanged except an observation-only
# counter recording the exact bytes dropped by the upstream join decision.
catch = (tree / "app/src/dev/idroid/panel/AudioCatchUp.java").read_text()
if "dropped = skip * frame;" not in catch:
    raise SystemExit("v0.14.1: audio observer counter not integrated")

for rel in ("app/src/dev/idroid/panel/NumberPad.java",
            "app/src/dev/idroid/panel/PadKeys.java"):
    if (tree / rel).exists():
        raise SystemExit(f"v0.14.1: forbidden optional keyboard in staging: {rel}")

sources = {
    rel: (tree / rel).read_text()
    for rel in ("app/src/dev/idroid/panel/HomeActivity.java",
                "app/src/dev/idroid/panel/MainActivity.java",
                "app/src/dev/idroid/panel/PanelLink.java",
                "app/src/dev/idroid/panel/Kernel.java",
                "app/src/dev/idroid/panel/GuestFiles.java",
                "app/src/dev/idroid/panel/IpaSettingsActivity.java",
                "app/src/dev/idroid/panel/LogShare.java",
                "app/src/dev/idroid/panel/UpdateCheck.java")
}
for rel, code in sources.items():
    for extra in ("NumberPad", "PadKeys", "padAttached", "padTap(", "IPA_FAST_CONVERT", "IPA_KEYBOARD_TRACE",
                  "ipa_gpu_trial_detail", "ipa_preload_enable"):
        if extra in code:
            raise SystemExit(f"v0.14.1: retired experiment '{extra}' survives in {rel}")
for rel in ("app/src/dev/idroid/panel/GuestRootPreflight.java",
            "app/src/dev/idroid/panel/LabUpdates.java",
            "app/src/dev/idroid/panel/PerformanceCapture.java"):
    if not (tree / rel).is_file():
        raise SystemExit(f"v0.14.1: missing required component {rel}")
if "LabUpdates.check(c, result)" not in sources["app/src/dev/idroid/panel/UpdateCheck.java"]:
    raise SystemExit("v0.14.1: updater still points at incompatible stable release line")
boot = sources["app/src/dev/idroid/panel/Kernel.java"]
preflight = 'GuestRootPreflight.verify(new File(home(c), "root"))'
airdrop = 'if (Device.current(c) == Device.PHONE) GuestAirDrop.start(c);'
if preflight not in boot or airdrop not in boot or boot.index(preflight) >= boot.index(airdrop):
    raise SystemExit("v0.14.1: guest-root preflight must precede GuestAirDrop root mutation")
if 'com.apple.mediaparserd' not in (tree / "tools/fwprep/board.go").read_text():
    raise SystemExit("v0.14.1: Frenzy media parser service missing from app-mode allowlist")
# Verify the actual merged source, not only checked-in overrides. Earlier
# v0.14.1 builds compiled successfully but emitted no child-fault context.
proc = (tree / "kernel/proc.cpp").read_text()
signals = (tree / "kernel/signals.cpp").read_text()
capture = (tree / "app/src/dev/idroid/panel/PerformanceCapture.java").read_text()
asserts = {
    "shared process journal": "crash_snapshot::Journal crash_journal" in proc,
    "parent exit snapshot": "child crash context guest-pid" in proc,
    "parent incident event": "IPA_INCIDENT, 125" in proc,
    "first signal breadcrumb": "proc::crash_enter(sig" in signals,
    "signal terminal classification": "crash_snapshot::kHostTerminal" in signals,
    "Java incident export": "event == 125" in capture,
}
missing = [key for key, ok in asserts.items() if not ok]
if missing:
    raise SystemExit("v0.14.2: missing staged crash capture hooks: " + ", ".join(missing))
for rel in ("kernel/ipa_crash_snapshot.h", "kernel/ipa_crash_hooks.h"):
    if not (tree / rel).is_file():
        raise SystemExit(f"v0.14.2: missing staged signal-safe header: {rel}")

print("v0.14.1: upstream GPU/audio preserved, optional experiments excluded, "
      "root preflight, updater, recorder and known media service present")
