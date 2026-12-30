#!/usr/bin/env python3
"""IPAEngine 0.3.22 -> in-app iOS -> independent unsigned Highway IPA on real ARM64 Android.

Run only on a TestingBot-approved free OSS account. Do not submit personal
accounts, Apple data or copyrighted commercial IPAs. Never claim that a screen
merely opened when an iOS app actually ran.
"""
import hashlib
import os
from pathlib import Path
import re
import time
import xml.etree.ElementTree as ET

from appium import webdriver
from appium.options.common import AppiumOptions
from appium.webdriver.client_config import AppiumClientConfig

OUT = Path(os.environ.get("TEST_RESULTS", "real-device-results"))
OUT.mkdir(exist_ok=True, parents=True)
PACKAGE = "dev.wenli767.ipaengine.experimental"
IPA = Path(os.environ["TEST_GAME_IPA"])
IPA_SHA = "53a44de2e807afaa10a81863c3bfef68e7e2b23acbb8f23a71b9baf97e57e56a"
DEVICE = "Mi 10"
APP_URL = os.environ["TESTINGBOT_APP_URL"]
TRACE = []
stage = "not_started"


def record(message):
    TRACE.append(f"{time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())} {message}")
    (OUT / "trace.txt").write_text("\n".join(TRACE) + "\n")


def evidence(driver, title):
    """Keep bounded UI evidence, never the full device file system."""
    try:
        driver.save_screenshot(str(OUT / f"{title}.png"))
    except Exception as exc:
        record(f"screenshot_{title}_error={type(exc).__name__}")
    try:
        (OUT / f"{title}.xml").write_text(driver.page_source[:250000], encoding="utf-8")
    except Exception as exc:
        record(f"ui_{title}_error={type(exc).__name__}")


def find_ui(driver, pattern, require_enabled=True):
    try:
        root = ET.fromstring(driver.page_source)
    except Exception:
        return None
    for el in root.iter():
        label = " ".join(str(el.attrib.get(k, "")) for k in ("text", "content-desc"))
        if not re.search(pattern, label, re.IGNORECASE):
            continue
        if require_enabled and el.attrib.get("enabled", "true") != "true":
            continue
        bounds = re.findall(r"\d+", el.attrib.get("bounds", ""))
        if len(bounds) == 4:
            x1, y1, x2, y2 = map(int, bounds)
            if x2 > x1 and y2 > y1:
                return ((x1+x2)//2, (y1+y2)//2, label[:100])
    return None


def tap(driver, found):
    x, y, label = found
    record(f"tap_visible={label}")
    driver.execute_script("mobile: clickGesture", {"x": x, "y": y})


def wait_ui(driver, pattern, seconds, interval=12):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        match = find_ui(driver, pattern)
        if match:
            return match
        time.sleep(interval)
    return None


def run():
    global stage
    data = IPA.read_bytes()
    if hashlib.sha256(data).hexdigest() != IPA_SHA:
        raise ValueError("Published Highway IPA SHA-256 does not match the downloaded file")
    if not APP_URL.startswith("tb://"):
        raise ValueError("TestingBot app URL must use verified tb:// storage")

    key = os.environ["TESTINGBOT_KEY"]
    secret = os.environ["TESTINGBOT_SECRET"]
    options = AppiumOptions().load_capabilities({
        "platformName": "Android",
        "appium:automationName": "UiAutomator2",
        "appium:deviceName": DEVICE,
        "appium:platformVersion": "12.0",
        "appium:app": APP_URL,
        "appium:appPackage": PACKAGE,
        "appium:autoGrantPermissions": True,
        "appium:newCommandTimeout": 3600,
        "tb:options": {
            "key": key,
            "secret": secret,
            "realDevice": True,
            "name": "IPAEngine v0.3.22 - lazy iOS - Highway Afterglow",
            "build": "ipaengine-free-snapdragon"
        }
    })
    config = AppiumClientConfig(remote_server_addr="https://hub.testingbot.com/wd/hub", timeout=420)
    stage = "device_allocation"
    record(f"request_real_device={DEVICE},android=12,expected_snapdragon=865")
    driver = webdriver.Remote(
        "https://hub.testingbot.com/wd/hub", options=options, client_config=config
    )
    try:
        record("device_session_acquired")
        stage = "ipaengine_setup"
        evidence(driver, "01-ipaengine-setup")
        # The first-run UI only enables Continue after iOS is prepared.
        ready = find_ui(driver, r"^Continue$")
        if not ready:
            stage = "ios_download"
            download = wait_ui(driver, r"Download.*iOS|iOS.*Download", 45, 5)
            if not download:
                record("blocked=no_enabled_in_app_download_button")
                evidence(driver, "02-ios-not-offered")
                return False
            tap(driver, download)
            # An isolated physical device should have unmetered network access.
            metered = find_ui(driver, r"Download anyway")
            if metered:
                tap(driver, metered)
            record("ios_in_app_download_started")
            evidence(driver, "02-ios-download-start")
            # Poll through Appium, keeping session alive and retaining snapshots.
            deadline = time.monotonic() + 1800
            i = 0
            while time.monotonic() < deadline:
                ready = find_ui(driver, r"^Continue$")
                if ready:
                    record("ios_setup_continue_enabled")
                    break
                i += 1
                if i % 6 == 0:
                    evidence(driver, "03-ios-download-progress")
                time.sleep(20)
            if not ready:
                record("blocked=ios_in_app_download_not_completed_before_deadline")
                evidence(driver, "04-ios-download-incomplete")
                return False
        stage = "ios_setup_complete"
        tap(driver, ready)
        time.sleep(6)
        evidence(driver, "05-ipaengine-home")
        stage = "game_import"
        # Use Appium pushFile on real Android, then IPAEngine's own document picker.
        driver.push_file(f"/sdcard/Download/{IPA.name}", data)
        record("verified_public_game_pushed_to_android_downloads")
        imported = wait_ui(driver, r"Import IPA|Import", 45, 4)
        if not imported:
            record("blocked=ipaengine_import_control_not_found")
            evidence(driver, "06-home-no-import")
            return False
        tap(driver, imported)
        time.sleep(3)
        evidence(driver, "07-document-picker")
        selected = find_ui(driver, r"Highway-Afterglow.*\.ipa")
        if not selected:
            downloads = find_ui(driver, r"Downloads?")
            if downloads:
                tap(driver, downloads)
                time.sleep(3)
                selected = find_ui(driver, r"Highway-Afterglow.*\.ipa")
        if not selected:
            record("blocked=game_ipa_not_visible_in_android_document_picker")
            evidence(driver, "08-ipa-not-visible")
            return False
        tap(driver, selected)
        stage = "ios_game_installing"
        evidence(driver, "09-game-installing")
        app = wait_ui(driver, r"Highway|Afterglow", 150, 6)
        if not app:
            record("blocked=game_not_reported_as_installed")
            evidence(driver, "10-game-install-unconfirmed")
            return False
        tap(driver, app)
        stage = "ios_game_launch"
        time.sleep(20)
        evidence(driver, "11-game-opening")
        time.sleep(30)
        evidence(driver, "12-game-after-30sec")
        a = OUT / "11-game-opening.png"
        b = OUT / "12-game-after-30sec.png"
        if not a.is_file() or not b.is_file():
            record("blocked=no_game_frame_evidence")
            return False
        distinct = hashlib.sha256(a.read_bytes()).digest() != hashlib.sha256(b.read_bytes()).digest()
        record(f"game_display_frames_changed={distinct}")
        # Changed screenshots alone do not prove gameplay; save evidence for review.
        stage = "game_display_observed_unverified"
        return True
    finally:
        try:
            driver.quit()
        except Exception:
            pass


if __name__ == "__main__":
    try:
        result = run()
        record(f"final_stage={stage},workflow_result={result}")
        if not result:
            raise SystemExit(2)
    except Exception as exc:
        record(f"failed_at={stage},exception={type(exc).__name__},message={str(exc)[:180]}")
        raise
