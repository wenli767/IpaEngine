#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only per-hunk v0.3.20 scope audit against official 0.3.0/pinned iDroid.
Source modules are compared to the original file, *not* misleading added-file
counts from overlay copies. An unexpected changed path or excluded feature fails.
"""
import difflib
import re
import subprocess
from pathlib import Path

BASE = "70960304e824a29070440e5e31af3fe80ae77698"
PIN = "4dd8a9ade0fcb81839612122e55c1730877cf5cc"
ROOT = Path(__file__).resolve().parents[2]

GROUPS = {
    "JIT/PAuth (only runtime performance correction)": """
        overlay/kernel/jit_pauth.h overlay/kernel/isa_compat.cpp
        overlay/kernel/bsd.cpp overlay/kernel/memobj.cpp overlay/kernel/vm.cpp
        overlay/kernel/mach.cpp overlay/kernel/mig.cpp
    """,
    "Existing opt-in recorder and manual markers": """
        overlay/kernel/ipa_perf.h overlay/kernel/ipa_perf_guest.h
        overlay/kernel/main.cpp overlay/kernel/proc.cpp overlay/kernel/signals.cpp
        overlay/app/src/dev/idroid/panel/PerformanceCapture.java
        overlay/app/src/dev/idroid/panel/PerformanceDeviceProbe.java
        overlay/app/src/dev/idroid/panel/IpaSettingsActivity.java
        overlay/app/src/dev/idroid/panel/MainActivity.java
        overlay/app/src/dev/idroid/panel/LogShare.java
        overlay/app/res/values/strings-ipa.xml
        overlay/app/res/values-ar/strings-ipa.xml
    """,
    "Joined gameplay frame-chain evidence only": """
        overlay/kernel/iokit.cpp overlay/app/jni/display.c
        overlay/app/jni/ipa_perf_android.h overlay/app/src/dev/idroid/panel/Gpu.java
        overlay/gpu/host/ipa_perf_gpu.h tools/overlay/patches/ipa-performance.patch
        tools/overlay/build-gpu-host.sh
    """,
    "Guest PCM writer/relay/Android audio diagnostics only": """
        overlay/kernel/hostlink.cpp overlay/kernel/ipa_audio_stats.h
        overlay/kernel/ipa_diagnostic.h overlay/app/src/dev/idroid/panel/AudioLink.java
        overlay/app/src/dev/idroid/panel/HostSocket.java
    """,
    "Tiny You manual loading/IPC chains": """
        overlay/kernel/ipc.cpp overlay/kernel/ipc.h
    """,
    "Upgrade from signed v0.3.18, guest-root and fwprep failure safety": """
        overlay/app/src/dev/idroid/panel/Kernel.java
        overlay/app/src/dev/idroid/panel/GuestFiles.java
        overlay/app/src/dev/idroid/panel/LaunchdPlistCheck.java
        overlay/app/src/dev/idroid/panel/RootPreflight.java
        overlay/app/src/dev/idroid/panel/UpdateSite.java
        tools/overlay/stage.sh tools/overlay/build.sh
        .github/workflows/build.yml
        overlay.lock
    """,
    "Host-only exact-source regression fixtures": """
        tools/android/RootPreflightTest.java tools/android/GuestJobTest.java
        tools/android/guest-job-test.py
        tools/performance/assessment.py tools/performance/assessment_test.py
        tools/performance/report.py tools/performance/report_test.py
        tools/performance/ring-test.cpp tools/performance/diagnostic-test.cpp
        tools/performance/jit-pauth-test.cpp
        tools/performance/zip-roundtrip-emitter.cpp
        tools/performance/zip-roundtrip-test.py
        tools/overlay/v0.3.20-diff-audit.py
        .github/workflows/v0.3.20-host-only.yml
    """,
}
ALLOWED = {}
for reason, items in GROUPS.items():
    for path in items.split():
        if path in ALLOWED:
            raise AssertionError("Ambiguous scope label: " + path)
        ALLOWED[path] = reason


def git(*args, cwd=ROOT, optional=False):
    p = subprocess.run(["git", *args], cwd=cwd, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True)
    if p.returncode and not optional:
        raise SystemExit(f"git {' '.join(args)} failed: {p.stderr}")
    return p.stdout if p.returncode == 0 else None


def baseline(path):
    old = git("show", f"{BASE}:{path}", optional=True)
    if old is not None:
        return old
    if path.startswith("overlay/"):
        return git("show", "HEAD:" + path[len("overlay/"):],
                   cwd=ROOT / "upstream/idroid", optional=True) or ""
    return ""


def reason(path, hunk, fallback):
    sample = hunk.lower()
    if path.endswith("Kernel.java"):
        if "rootpreflight" in sample or "prepfailure" in sample:
            return "Read-only reused-root gate / fail closed on guest preparation"
        if "ipa_jit_pauth" in sample:
            return "Eligible non-Safe-Boot proven JIT request"
        return "Existing opt-in recorder lifecycle or guest state"
    if path.endswith("bsd.cpp"):
        return ("Guest PCM loss/format/writer identity only" if
                "speaker_" in sample or "diagnostic" in sample else
                "JIT alias and maximum-protection provenance")
    if path.endswith("GuestFiles.java"):
        return "Actual v0.3.18 checked fwprep command/failure path; no migration"
    if path.endswith("ipa-performance.patch"):
        return "GPU host call/return and swap-to-Android packet joins on v0.11"
    return fallback


def main():
    pin = git("-C", "upstream/idroid", "rev-parse", "HEAD").strip()
    if pin != PIN:
        raise SystemExit("Source audit refused wrong pinned iDroid revision: " + pin)
    if subprocess.run(["git", "merge-base", "--is-ancestor", BASE, "HEAD"],
                      cwd=ROOT).returncode:
        raise SystemExit("Official 0.3.0 is not an ancestor")
    changed = set(git("diff", "--name-only", BASE, "--").splitlines())
    code = {p for p in changed if p != "PENDING.md" and not p.startswith("docs/")}
    unknown = sorted(code - ALLOWED.keys())
    if unknown:
        raise SystemExit("UNAUTHORIZED changed file(s): " + ", ".join(unknown))
    absent = sorted(ALLOWED.keys() - code)
    if absent:
        raise SystemExit("Approved source/hunk manifest drift (missing): " + ", ".join(absent))
    # The pinned APK supplies the adapter; only the instrumented host may
    # be replaced. A source-only gate must catch another shim rebuild.
    gpu_host = (ROOT / "tools/overlay/build-gpu-host.sh").read_text()
    if ("build-gpu.sh" in gpu_host or "gpu/driver/libidroid_vulkan.so" not in gpu_host
            or "sha256sum -c" not in gpu_host):
        raise SystemExit("GPU scope drift: preserve the pinned Vulkan adapter")
    total = 0
    for path in sorted(code):
        old = baseline(path)
        new = (ROOT / path).read_text()
        delta = list(difflib.unified_diff(old.splitlines(), new.splitlines(),
                                           fromfile="pinned/" + path,
                                           tofile="candidate/" + path, n=3))
        if not delta:
            raise SystemExit("Manifest lists unchanged source: " + path)
        groups = []
        current = []
        for line in delta[2:]:
            if line.startswith("@@ "):
                if current:
                    groups.append(current)
                current = [line]
            elif current:
                current.append(line)
        if current:
            groups.append(current)
        if not groups:
            raise SystemExit("No diff hunks: " + path)
        print(f"### {path} — {len(groups)} hunk(s)")
        for hunk in groups:
            added = [x[1:] for x in hunk[1:] if x.startswith("+") and not x.startswith("+++")]
            if path.startswith("overlay/") and any(
                re.search(r"\bIPA_(FAST_CONVERT|PCM_QOS_REPAIR|IPC_EMPTY|IPC_SENDER|READAHEAD|GPU_DEFER)\b|"
                          r"\bipa_experiment::|\bExperimentState\.", row)
                for row in added
            ):
                raise SystemExit("Excluded runtime experiment imported: " + path)
            why = reason(path, "\n".join(hunk), ALLOWED[path])
            print(f"  {hunk[0]} — {why}")
            if added:
                print("    +" + added[0].strip()[:120])
            total += 1
    print(f"PASS: {len(code)} changed implementation/verification files, "
          f"{total} exact changed hunks, no unexpected files/experiment flags; "
          f"official base {BASE[:12]}, pinned v0.11 {PIN[:12]}.")
    print("Other differences: plan/audit/handoff Markdown only. No APK build performed.")


if __name__ == "__main__":
    main()
