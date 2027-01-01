#!/usr/bin/env python3
"""Verify staged source and promoted APK configuration."""
import os
from pathlib import Path
import subprocess

def require(ok, message):
    if not ok:
        raise SystemExit(message)

env = os.environ
pin = subprocess.check_output(["git", "-C", "upstream/idroid", "rev-parse", "HEAD"], text=True).strip()
require(pin == "4dd8a9ade0fcb81839612122e55c1730877cf5cc", "Review iDroid pin and export contract")
meta = dict(line.split("=", 1) for line in Path("channels/standalone019.properties").read_text().splitlines())
require(meta["package"] == env["APP_ID"] == "dev.wenli767.ipaengine.standalone019", "Wrong package")
require(int(env["VERSION_CODE"]) >= max(103244, int(meta["code"])), "Bump the standalone version code")
require(env["APP_NAME"] == "IPAEngine " + env["MILESTONE"], "Label and version disagree")
panel = Path("out/tree/app/src/dev/idroid/panel")
check = (panel / "UpdateCheck.java").read_text()
require("/main/channels/standalone019.properties" in check and "/releases/latest" not in check,
        "Unsafe updater destination")
require("com.apple.mediaparserd" in Path("out/tree/tools/fwprep/board.go").read_text(),
        "Frenzy media service missing")
capture = (panel / "PerformanceCapture.java").read_text()
require("WriterIdentity.recheck" in capture and "sampleWriter(token)" in capture, "Missing writer checks")
