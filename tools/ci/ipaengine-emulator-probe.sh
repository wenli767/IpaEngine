#!/usr/bin/env bash
# Isolated, public-log-safe feasibility check. No IPA, Apple firmware or user data.
set -euo pipefail

PACKAGE="dev.wenli767.ipaengine.experimental"
SOURCE_RUN="52693817433"
SOURCE_COMMIT="fa9d56aec5533b2b2570dce4b92394f404a41a41"
ARTIFACT="IpaEngine-v0.3.22"
RESULTS="$GITHUB_WORKSPACE/emulator-results"
DIST="$RUNNER_TEMP/ipaengine-0322"
APK="$DIST/IpaEngine-v0.3.22.apk"
mkdir -p "$RESULTS" "$DIST"
status="probe-did-not-complete"
notes=""

finish() {
  local code="$?"
  printf 'status=%s\nexit_code=%s\npackage=%s\nversion=0.3.22\nsource_run=%s\nsource_commit=%s\napi=35\narch=x86_64\n' \
    "$status" "$code" "$PACKAGE" "$SOURCE_RUN" "$SOURCE_COMMIT" > "$RESULTS/summary.txt"
  printf '%s\n' "$notes" >> "$RESULTS/summary.txt"
  {
    printf '### Free IPAEngine 0.3.22 emulator feasibility\n'
    printf 'Status: **%s** (probe exit code %s)\n\n' "$status" "$code"
    printf 'APK: existing v0.3.22 signed artifact from run [%s](https://github.com/wenli767/IpaEngine/actions/runs/%s), commit %s.\n\n' "$SOURCE_RUN" "$SOURCE_RUN" "$SOURCE_COMMIT"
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

# Reuse the exact verified v0.3.22 APK; no new build, signing secret, or release.
status="artifact-download-failed"
gh run download "$SOURCE_RUN" --repo "$GITHUB_REPOSITORY" --name "$ARTIFACT" --dir "$DIST"
test -s "$APK"
test -s "$DIST/notes.md"
python3 - "$DIST/notes.md" "$APK" "$RESULTS/apk-sha256.txt" <<'PY'
import hashlib, pathlib, re, sys
notes = pathlib.Path(sys.argv[1]).read_text()
apk = pathlib.Path(sys.argv[2])
match = re.search(r"(?m)^IPAEngine-Release: versionCode=103262 asset=IpaEngine-v0\.3\.22\.apk sha256=([0-9a-f]{64})$", notes)
if not match:
    raise SystemExit("Missing v0.3.22 APK SHA-256 metadata in original signed-build notes")
actual = hashlib.file_digest(apk.open("rb"), "sha256").hexdigest()
if actual != match.group(1):
    raise SystemExit(f"APK checksum mismatch: {actual}")
pathlib.Path(sys.argv[3]).write_text("sha256=" + actual + "\nsource_run=52693817433\n")
PY

status="android-install-failed"
if ! adb install -r "$APK" > "$RESULTS/install.txt" 2>&1; then
  notes="Android refused the v0.3.22 APK; inspect install.txt and the emulator ABI properties."
  cat "$RESULTS/install.txt"
  exit 1
fi
cat "$RESULTS/install.txt"
adb shell dumpsys package "$PACKAGE" 2>/dev/null | grep -E 'versionCode=|versionName=' | head -n 4 > "$RESULTS/package-version.txt" || true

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
