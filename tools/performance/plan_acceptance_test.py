#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Non-APK source-contract gate against docs/v0.3.19-single-run-evidence-plan.md.

This is not on-device verification; passing it cannot authorize a claim that
lag, audio or loading improved. The release job must require this gate.
"""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BASE = "4e9f9dbd9de69b921d15e163d8c1a10414535d21"

REQUIRED = {
    "overlay/kernel/ipa_audio_stats.h": [
        "connection_received", "connection_sent", "connection_backlog",
        "connection_disconnect", "IPA_GUEST, 135", "IPA_GUEST, 136"],
    "overlay/kernel/hostlink.cpp": [
        "stats.begin_connection(connection)", "stats.finish_connection()",
        "stats.connection_sent +=", "stats.connection_disconnect +="],
    "overlay/kernel/iokit.cpp": [
        "diagnostic_swap(swap, 1)", "diagnostic_swap(swap, 3,",
        "diagnostic_swap(swap, 4,", "diagnostic_swap(swap, 6,",
        "diagnostic_swap_span(*swap, 11", "diagnostic_swap_span(*swap, 12",
        "diagnostic_swap_span(*swap, 13", "diagnostic_swap_span(*swap, 14"],
    "tools/overlay/frame-chain.py": [
        "ipa_gpu_mark(75", "ipa_gpu_mark(76", "diagnostic_owner",
        "expected one anchor"],
    "tools/overlay/stage.sh": [
        "frame-chain.py", "ipa-source-revision.txt"],
    "overlay/kernel/ipc.cpp": [
        "uint64_t{1} << 32", "uint64_t{2} << 32",
        "uint64_t{3} << 32", "uint64_t{4} << 32", "IPA_GUEST, 134",
        "m->reply_port != kDead"],
    "overlay/app/src/dev/idroid/panel/PerformanceCapture.java": [
        "(event >= 128 && event <= 136)", "case 3: return event >= 60 && event <= 76",
        "recorderStarted(c, token)"],
    "overlay/app/src/dev/idroid/panel/ExperimentState.java": [
        "Source revision:", "Recorder boot:", "recorder.applied", "recorder.token"],
    "overlay/scripts/build-apk.sh": [
        "assets/ipa-source-revision.txt"],
    "tools/performance/report.py": [
        "return 60 <= event <= 76", "135, 136"],
    "tools/performance/assessment.py": [
        "def assess_session", "def human_assessment", "def read_export",
        "boot_join_verified", "observed_complete_ipc_chains",
        "fully_joined_swap_count", "joined_connections",
        "no proven dependency from any individual IPC"],
    "tools/performance/assessment_test.py": [
        "test_all_three_paths_have_exact_joins_not_timestamps",
        "test_reply_port_reuse_is_never_declared_a_join",
        "test_missing_playable_marker_does_not_imply_loading_duration",
        "test_boot_mismatch_cannot_credit_requested_toggle",
        "test_one_zip_yields_json_and_human_report"],
}
ALLOWED_OVERLAY = {
    "overlay/kernel/hostlink.cpp", "overlay/kernel/ipa_audio_stats.h",
    "overlay/kernel/iokit.cpp", "overlay/kernel/ipc.cpp",
    "overlay/kernel/ipa_perf.h",
    "overlay/app/src/dev/idroid/panel/PerformanceCapture.java",
    "overlay/app/src/dev/idroid/panel/ExperimentState.java",
    "overlay/scripts/build-apk.sh",
}


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def main():
    missing = []
    for name, clauses in REQUIRED.items():
        p = ROOT / name
        if not p.is_file():
            missing.append(f"{name}: missing")
            continue
        content = p.read_text()
        for clause in clauses:
            if clause not in content:
                missing.append(f"{name}: no evidence of {clause!r}")

    diffs = git("diff", "--name-only", BASE, "HEAD", "--", "overlay/").splitlines()
    unexpected = sorted(set(diffs) - ALLOWED_OVERLAY)
    if unexpected:
        missing.append(f"unapproved runtime overlay paths: {unexpected}")

    for unchanged in (
        "overlay/app/src/dev/idroid/panel/AudioLink.java",
        "overlay/app/src/dev/idroid/panel/JitPauth.java",
        "overlay/app/src/dev/idroid/panel/Kernel.java",
    ):
        if git("diff", "--name-only", BASE, "HEAD", "--", unchanged):
            missing.append(f"unapproved performance/runtime behavior change: {unchanged}")

    pinned = git("-C", "upstream/idroid", "rev-parse", "HEAD")
    if pinned != "4dd8a9ade0fcb81839612122e55c1730877cf5cc":
        missing.append(f"changed pinned iDroid revision: {pinned}")

    # Real launch→playable is intentionally manual when the game-internal entry
    # cannot be observed. This is a device acceptance gate, not forged in CI.
    plan = (ROOT / "docs/v0.3.19-single-run-evidence-plan.md").read_text()
    if "No iOS CoreAudio driver rebuild" not in plan or "Gate D" not in plan:
        missing.append("approved plan/exclusions or device gate absent")

    if missing:
        for line in missing:
            print("BLOCK BEFORE APK: " + line, file=sys.stderr)
        return 1
    print("PREBUILD GATE PASS: audio, swap-host-display, service-reply, boot-contract,")
    print("schema, ZIP assessment and pinned baseline source requirements present.")
    print("DEVICE GATE PENDING: one owner S20 session and Share logs ZIP; no performance")
    print("or application-readiness root cause has been claimed without device evidence.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
