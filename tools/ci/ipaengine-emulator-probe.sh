#!/usr/bin/env bash
# Isolated, public-log-safe feasibility check. No IPA, Apple firmware or user data.
set -euo pipefail

PACKAGE="dev.wenli767.ipaengine.idroid14"
RESULTS="$GITHUB_WORKSPACE/emulator-results"
APK="$RUNNER_TEMP/ipaengine-feasibility.apk"
mkdir -p "$RESULTS"
status="probe-did-not-complete"
notes=""

finish() {
  local code="$?"
  printf 'status=%s\nexit_code=%s\npackage=%s\napk_sha256=%s\napi=35\narch=x86_64\n' \
    "$status" "$code" "$PACKAGE" \
    "779e44af29b9a6f47dc02e19c7ec3f96694a3ec0c3908fa97c10216aa2af5aef" \
    > "$RESULTS/summary.txt"
  printf '%s\n' "$notes" >> "$RESULTS/summary.txt"
  {
    printf '### Free IPAEngine emulator feasibility\n'
    printf 'Status: **%s** (probe exit code %s)\n\n' "$status" "$code"
    printf 'APK: verified 0.14.1 Lab test APK (independent package).\n\n'
    printf 'This test covers **Android APK installation and launcher startup only**. It does not install Apple firmware, import an IPA, launch Frenzy, test iOS graphics/audio, or measure gameplay.\n'
  } >> "$GITHUB_STEP_SUMMARY"
}
trap finish EXIT

printf 'Android properties\n' > "$RESULTS/environment.txt"
for prop in ro.build.version.sdk ro.product.cpu.abi ro.product.cpu.abilist ro.dalvik.vm.native.bridge ro.kernel.qemu; do
  printf '%s=' "$prop" >> "$RESULTS/environment.txt"
  adb shell getprop "$prop" | tr -d '\r' >> "$RESULTS/environment.txt"
done
adb devices -l >> "$RESULTS/environment.txt"

# Test the exact, already-verified public release. No build/signing secret needed.
curl --fail --location --silent --show-error --retry 2 --connect-timeout 15 --max-time 150 \
  --output "$APK" \
  'https://github.com/wenli767/IpaEngine/releases/download/ipaengine-idroid14-v0.14.1-test.9e63538-r161/IpaEngine-TEST-9e63538.apk'
printf '%s  %s\n' \
  '779e44af29b9a6f47dc02e19c7ec3f96694a3ec0c3908fa97c10216aa2af5aef' \
  "$APK" | sha256sum -c - > "$RESULTS/apk-sha256.txt"

status="android-install-failed"
if ! adb install -r "$APK" > "$RESULTS/install.txt" 2>&1; then
  notes="Android refused the APK; inspect install.txt and the emulator ABI properties."
  cat "$RESULTS/install.txt"
  exit 1
fi
cat "$RESULTS/install.txt"

status="android-launch-failed"
adb logcat -c || true
if ! adb shell monkey -p "$PACKAGE" -c android.intent.category.LAUNCHER 1 \
  > "$RESULTS/launch.txt" 2>&1; then
  notes="Launcher command failed; inspect launch.txt."
  exit 1
fi
sleep 15
adb shell dumpsys activity activities > "$RESULTS/activities.txt" || true
adb logcat -d -v threadtime -t 3500 2>/dev/null \
  | grep -Ei 'ipaengine|idroid|AndroidRuntime|FATAL EXCEPTION|Fatal signal|linker|UnsatisfiedLinkError|native.bridge' \
  | tail -n 250 > "$RESULTS/relevant-logcat.txt" || true
adb shell screencap -p /sdcard/ipaengine-feasibility.png >/dev/null 2>&1 \
  && adb pull /sdcard/ipaengine-feasibility.png "$RESULTS/screenshot.png" >/dev/null 2>&1 || true

pid="$(adb shell pidof "$PACKAGE" 2>/dev/null | tr -d '\r' || true)"
printf 'pid=%s\n' "$pid" > "$RESULTS/process.txt"
if [ -z "$pid" ]; then
  notes="The installed Android app did not remain running; inspect relevant-logcat.txt and launch.txt."
  exit 1
fi
status="android-ui-process-running"
notes="An Android app process was observed. iOS guest boot, ARM64 execution, GPU/audio compatibility and gameplay remain untested."
