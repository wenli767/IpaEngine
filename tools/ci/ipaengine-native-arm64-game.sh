#!/usr/bin/env bash
# Cached native-ARM64 Android test with upstream IPAEngine v0.3.0.
# Never download 11 GB of Apple firmware or run an IPA when Android cannot boot.
set -euo pipefail

RESULTS="${GITHUB_WORKSPACE:-$PWD}/native-arm64-results"
mkdir -p "$RESULTS"
OUTPUT="$RESULTS/capabilities.txt"
STATUS="unsupported"
REASONS=()
MIN_FREE_BYTES=3000000000
VERSION="0.3.0"
SOURCE="Ma7moud3ly/IpaEngine v0.3.0 upstream release, SHA256 aa51ca32ea9a193646a9da14cfb1ad0c2fef848e769b8e1678da43412e0b3113"
GAME="Highway Afterglow (unsigned, no account)"

ARCH="$(uname -m)"
KERNEL="$(uname -r)"
RAM_KIB="$(awk '/^MemTotal:/ {print $2}' /proc/meminfo)"
FREE_BYTES="$(df -P -B 1 "${RUNNER_TEMP:-$PWD}" | awk 'END {print $4}')"
OS="$(grep '^PRETTY_NAME=' /etc/os-release | cut -d= -f2- | tr -d '"')"
BINDER_DEVICES="none"
KVM="unavailable"
BINDER_KERNEL="absent"
if [ -e /dev/kvm ]; then KVM="present"; fi

# Redroid/Waydroid require Android Binder IPC from the HOST kernel.
# Modprobe only when a matching module is installed on this ephemeral runner.
if ! grep -qw binder /proc/filesystems 2>/dev/null &&
   command -v modinfo >/dev/null &&
   modinfo binder_linux >/dev/null 2>&1; then
  sudo modprobe binder_linux devices=binder,hwbinder,vndbinder || true
fi
if grep -qw binder /proc/filesystems 2>/dev/null; then BINDER_KERNEL="present"; fi
for d in /dev/binder /dev/hwbinder /dev/vndbinder /dev/binderfs/binder; do
  if [ -e "$d" ]; then BINDER_DEVICES="$d"; break; fi
done

if [ "$ARCH" != "aarch64" ]; then
  REASONS+=("Host CPU is $ARCH, not native ARM64")
fi
if [ "$BINDER_KERNEL" != "present" ] && [ "$BINDER_DEVICES" = "none" ]; then
  REASONS+=("Host kernel lacks Android Binder IPC: an ARM64 Android container cannot boot")
fi
if [ "$FREE_BYTES" -lt "$MIN_FREE_BYTES" ]; then
  REASONS+=("Free disk $FREE_BYTES bytes is below IPAEngine's 3 GB lazy in-app iOS installer requirement")
fi
if [ "$RAM_KIB" -lt $((3 * 1024 * 1024)) ]; then
  REASONS+=("RAM below IPAEngine's 3 GiB setup warning threshold")
fi

{
  printf 'runner_arch=%s\nos=%s\nkernel=%s\n' "$ARCH" "$OS" "$KERNEL"
  printf 'ram_kib=%s\nfree_disk_bytes=%s\nminimum_ios_setup_bytes=%s\n' "$RAM_KIB" "$FREE_BYTES" "$MIN_FREE_BYTES"
  printf 'kvm=%s\nbinder_kernel=%s\nbinder_device=%s\n' "$KVM" "$BINDER_KERNEL" "$BINDER_DEVICES"
  printf 'ipaengine_version=%s\nsource=%s\ngame=%s\n' "$VERSION" "$SOURCE" "$GAME"
  printf 'android_apk_install=not_attempted_on_entry\nios_firmware_download=not_attempted_on_entry\n'
  printf 'ios_boot=not_attempted_on_entry\ngame_install=not_attempted_on_entry\ngame_run=not_attempted_on_entry\n'
} > "$OUTPUT"

if [ "${#REASONS[@]}" -gt 0 ]; then
  printf 'result=BLOCKED\n' >> "$OUTPUT"
  printf '%s\n' "${REASONS[@]}" | sed 's/^/blocker=/' >> "$OUTPUT"
  {
    echo '### Free native ARM64 IPAEngine 0.3.0 game test'
    echo ''
    echo '**BLOCKED before downloading Apple firmware or installing a game.**'
    echo ''
    echo "Native runner: \`$ARCH\`; kernel: \`$KERNEL\`; Android Binder: \`$BINDER_KERNEL\`; KVM: \`$KVM\`."
    echo ''
    for reason in "${REASONS[@]}"; do printf -- '- %s\n' "$reason"; done
    echo ''
    echo 'This does **not** prove the iOS runtime or game works. It confirms the requirements for in-app setup are unavailable on this free runner.'
    echo 'The prior working x86-64 Android UI test remains historical evidence, not a native ARM64 game test.'
  } >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  cat "$OUTPUT"
  exit 1
fi

# A native ARM64 Android container does not require KVM; it requires Binder.
# If the host has Binder, run Android 13 and use the exact tested v0.3.0 APK.
STATUS="android-container-starting"
echo "host_android_binder=present" >> "$OUTPUT"
sudo apt-get update -qq > "$RESULTS/apt.txt" 2>&1
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq adb >> "$RESULTS/apt.txt" 2>&1
docker pull --platform linux/arm64 redroid/redroid:13.0.0_64only-latest > "$RESULTS/redroid-pull.txt"
docker run -d --rm --privileged --platform linux/arm64 \
  --name ipaengine-free-arm64 \
  -v "$RUNNER_TEMP/redroid-data:/data" \
  -p 127.0.0.1:5555:5555 \
  redroid/redroid:13.0.0_64only-latest \
  androidboot.redroid_width=1080 androidboot.redroid_height=2400 androidboot.redroid_dpi=420 \
  > "$RESULTS/redroid-id.txt"
for i in $(seq 1 80); do
  adb connect 127.0.0.1:5555 >> "$RESULTS/adb-connect.txt" 2>&1 || true
  if [ "$(adb -s 127.0.0.1:5555 shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ]; then
    break
  fi
  sleep 5
done
if [ "$(adb -s 127.0.0.1:5555 shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" != 1 ]; then
  docker logs --tail 150 ipaengine-free-arm64 > "$RESULTS/redroid-log.txt" 2>&1 || true
  echo "result=BLOCKED_ANDROID_BOOT" >> "$OUTPUT"
  exit 1
fi
ADB="adb -s 127.0.0.1:5555"
$ADB shell getprop ro.product.cpu.abilist > "$RESULTS/android-abi.txt"
grep -q arm64 "$RESULTS/android-abi.txt" || { echo "result=BLOCKED_NOT_ARM64_ANDROID" >> "$OUTPUT"; exit 1; }

# IPAEngine's existing, documented Android 12+ child-process setup. Only
# changes disposable Redroid state, never any personal phone.
{
  $ADB shell device_config set_sync_disabled_for_tests persistent
  $ADB shell device_config put activity_manager max_phantom_processes 2147483647
  $ADB shell settings put global settings_enable_monitor_phantom_procs false
  echo "phantom_limit_setting=$($ADB shell device_config get activity_manager max_phantom_processes | tr -d '\r')"
  echo "phantom_monitor_setting=$($ADB shell settings get global settings_enable_monitor_phantom_procs | tr -d '\r')"
} > "$RESULTS/android-child-process-setup.txt" 2>&1
echo "android_child_process_configured=true" >> "$OUTPUT"


STATE_MARKER="$RUNNER_TEMP/redroid-data/.ipaengine-v03-ios-ready"
RESTORED=false
if [ -f "$STATE_MARKER" ]; then
  # Validate INSIDE Redroid: /data/user/0 can be an absolute /data/data
  # symlink that does not resolve correctly on the host bind-mount path.
  if ! docker exec -u 0 ipaengine-free-arm64 /system/bin/sh -c \
      'test -s /data/user/0/ma7moud3ly.ipaengine/files/ios.index.gz &&
       test -f /data/user/0/ma7moud3ly.ipaengine/files/root/sbin/launchd' \
       > "$RESULTS/restored-ios-validation.txt" 2>&1; then
    docker exec -u 0 ipaengine-free-arm64 /system/bin/sh -c \
      'ls -ld /data/user/0/ma7moud3ly.ipaengine/files/ios.index.gz /data/user/0/ma7moud3ly.ipaengine/files/root/sbin/launchd' \
      >> "$RESULTS/restored-ios-validation.txt" 2>&1 || true
    echo "result=BLOCKED_INVALID_RESTORED_IOS_STATE" >> "$OUTPUT"
    exit 1
  fi
  RESTORED=true
elif [ "${ALLOW_BOOTSTRAP:-false}" != true ]; then
  echo "result=BLOCKED_NO_SAVED_STATE_BOOTSTRAP_NOT_AUTHORIZED" >> "$OUTPUT"
  exit 1
fi
echo "state_restored=$RESTORED" >> "$OUTPUT"
if [ "$RESTORED" = true ]; then echo "restore_verified=marker_and_ios_files" >> "$OUTPUT"; fi
# Install official upstream v0.3.0 only on a new, explicitly authorized bootstrap.
# On restored Android, NEVER reinstall the base: an update must have matching
# package identity and signing certificate, and is applied only when requested.
mkdir -p "$RUNNER_TEMP/ipaengine-apk"
if [ -n "${UPDATE_APK_PATH:-}" ]; then
  [ "$RESTORED" = true ] || { echo "result=BLOCKED_UPDATE_REQUIRES_SAVED_STATE" >> "$OUTPUT"; exit 1; }
  [ -s "$UPDATE_APK_PATH" ] || { echo "result=BLOCKED_UPDATE_APK_MISSING" >> "$OUTPUT"; exit 1; }
  $ADB install -r "$UPDATE_APK_PATH" > "$RESULTS/apk-update.txt" 2>&1 || {
    echo "result=BLOCKED_UPDATE_IDENTITY_SIGNATURE_OR_INSTALL" >> "$OUTPUT"; exit 1;
  }
  echo "apk_update=installed_in_place" >> "$OUTPUT"
elif [ "$RESTORED" != true ]; then
  BASE="$RUNNER_TEMP/ipaengine-apk/IpaEngine-v0.3.0.apk"
  curl --fail --location --silent --show-error --retry 3 \
    -o "$BASE" "https://github.com/Ma7moud3ly/IpaEngine/releases/download/v0.3.0/IpaEngine-v0.3.0.apk" \
    > "$RESULTS/apk-download.txt" 2>&1
  echo "aa51ca32ea9a193646a9da14cfb1ad0c2fef848e769b8e1678da43412e0b3113  $BASE" \
    | sha256sum -c - > "$RESULTS/apk-sha256.txt" 2>&1
  $ADB install "$BASE" > "$RESULTS/apk-install.txt" 2>&1 || {
    echo "result=BLOCKED_BASE_APK_INSTALL" >> "$OUTPUT"; exit 1;
  }
  echo "apk_base=upstream_v0.3.0" >> "$OUTPUT"
else
  echo "apk_base=restored_no_reinstall" >> "$OUTPUT"
fi
$ADB shell pm path ma7moud3ly.ipaengine > "$RESULTS/apk-path.txt" 2>&1
grep -q '^package:' "$RESULTS/apk-path.txt" || {
  echo "result=BLOCKED_EXPECTED_PACKAGE_MISSING" >> "$OUTPUT"; exit 1;
}
ui_capture() {
  local label="$1"
  timeout 40 $ADB shell uiautomator dump /sdcard/window.xml > "$RESULTS/$label-ui-dump.txt" 2>&1 || true
  $ADB pull /sdcard/window.xml "$RESULTS/$label.xml" > "$RESULTS/$label-ui-pull.txt" 2>&1 || true
  $ADB exec-out screencap -p > "$RESULTS/$label.png" 2> "$RESULTS/$label-screencap.txt" || true
}
ui_find() {
  # Pattern is matched against all node label/description fields, not a screenshot.
  python3 - "$1" "$2" <<'PY'
import pathlib,re,sys,xml.etree.ElementTree as ET
p=pathlib.Path(sys.argv[1]);pat=sys.argv[2]
if p.is_file():
    try:
        root=ET.parse(p).getroot()
        for n in root.iter("node"):
            label=(n.get("text","")+" "+n.get("content-desc","")).strip()
            if re.search(pat,label,re.I) and n.get("enabled","true")=="true":
                box=re.findall(r'\d+',n.get("bounds",""))
                if len(box)==4:
                    x1,y1,x2,y2=map(int,box)
                    if x2>x1 and y2>y1:
                        print((x1+x2)//2,(y1+y2)//2)
                        break
    except (ET.ParseError,ValueError):
        pass
PY
}
ui_tap() {
  local coords="$(ui_find "$1" "$2")"
  if [ -z "$coords" ]; then return 1; fi
  echo "tap_pattern=$2 coords=$coords" >> "$OUTPUT"
  $ADB shell input tap $coords
}

# Summarize ONLY screens captured from the running Android UI. Screenshots and
# full XML remain in the Actions artifact; this file is a navigable index.
build_ui_catalog() {
  python3 - "$RESULTS" <<'PY'
from pathlib import Path
from xml.etree import ElementTree as ET
import sys

root = Path(sys.argv[1])
routes = [
    ("before-import", "Home", "Start IPAEngine; no menu selection"),
    ("catalog-settings-top", "Settings / top", "Home -> Settings"),
    ("catalog-theme-options", "Theme choices", "Settings -> Theme (no selection)"),
    ("catalog-language-options", "Language choices", "Settings -> Language (no selection)"),
    ("catalog-graphics-options", "Graphics choices", "Settings -> Graphics (no selection)"),
    ("catalog-settings-bottom", "Settings / lower", "Settings -> scroll down"),
    ("catalog-app-menu", "App menu", "Home -> More for Highway Afterglow (no selection)"),
    ("catalog-home-return", "Home / returned", "Back to Home"),
    ("before-game-launch", "Before game launch", "Home -> installed app"),
    ("game-at-20s", "Game +20 s", "Game launch attempted"),
    ("game-at-60s", "Game +60 s", "Game launch attempted"),
    ("game-at-70s", "Game +70 s", "Game launch attempted"),
]
out = [
    "# IPAEngine Android UI catalogue (observed evidence)",
    "",
    "Generated from this run's screenshots and Android UI hierarchy. "
    "**Only captured screens are included.** Labels and checked/selected flags "
    "are observations, not a promise that the same UI will occur in other versions.",
    "",
    "Android: native ARM64 Redroid 13; IPAEngine baseline: upstream v0.3.0. "
    "All actions were navigation-only; settings and installed apps were not changed.",
    "",
]
for name, title, path in routes:
    png, xml = root / (name + ".png"), root / (name + ".xml")
    if not png.is_file() or png.stat().st_size == 0:
        continue
    out += [f"## {title}", "", f"Path: {path}.", "",
            f"[Screenshot]({png.name})" +
            (f" | [UI hierarchy]({xml.name})" if xml.is_file() else ""), ""]
    labels = []
    if xml.is_file():
        try:
            for node in ET.parse(xml).getroot().iter("node"):
                title = " ".join(filter(None, (node.get("text", ""), node.get("content-desc", "")))).strip()
                if not title:
                    continue
                title = title.replace("\n", " ").replace("|", "/").replace("`", "'")
                properties = ["enabled=" + node.get("enabled", "?")]
                for k in ("clickable", "checked", "selected"):
                    if node.get(k) == "true":
                        properties.append(k + "=true")
                labels.append(f"- `{title[:110]}` ({', '.join(properties)})")
        except ET.ParseError:
            pass
    out += labels[:85] if labels else ["- No readable UI labels; inspect the screenshot."]
    if len(labels) > 85:
        out.append(f"- ({len(labels) - 85} additional labels omitted)")
    out.append("")
(root / "ui-catalog.md").write_text("\n".join(out) + "\n")
PY
}

if [ "$RESTORED" = true ]; then
  echo "ios_install_skipped=restored" >> "$OUTPUT"
  $ADB shell am start -n ma7moud3ly.ipaengine/dev.idroid.panel.HomeActivity \
    > "$RESULTS/ipaengine-launch.txt" 2>&1
  sleep 5
else
# HomeActivity is the exported launcher; IPAEngine redirects to private setup.
$ADB shell am start -n ma7moud3ly.ipaengine/dev.idroid.panel.HomeActivity \
  > "$RESULTS/ipaengine-launch.txt" 2>&1 || true
sleep 12
$ADB devices -l > "$RESULTS/adb-state.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/activities.txt" 2>&1 || true
$ADB shell dumpsys window > "$RESULTS/window.txt" 2>&1 || true
$ADB shell pidof ma7moud3ly.ipaengine > "$RESULTS/app-pid.txt" 2>&1 || true
$ADB logcat -d -t 3000 > "$RESULTS/launch-logcat.txt" 2>&1 || true
$ADB exec-out screencap -p > "$RESULTS/ipaengine-setup.png" 2> "$RESULTS/screencap-stderr.txt" || true
$ADB shell uiautomator dump /sdcard/window.xml > "$RESULTS/uiautomator.txt" 2>&1 || true
$ADB pull /sdcard/window.xml "$RESULTS/ipaengine-setup.xml" > "$RESULTS/pull-ui.txt" 2>&1 || true
if [ ! -s "$RESULTS/ipaengine-setup.xml" ]; then
  # Keep explicit evidence for a missing Android display/UI instead of a false
  # claim that firmware is unavailable.
  echo "result=BLOCKED_ANDROID_UI_AUTOMATION" >> "$OUTPUT"
  echo "reason=Could not capture UI hierarchy after launching exported HomeActivity" >> "$OUTPUT"
  exit 1
fi

# Identify the exact enabled, clickable Button -- not the preceding paragraph
# that also contains the words "download" and "iOS".
capture_setup() {
  local label="$1"
  timeout 30 $ADB shell uiautomator dump /sdcard/window.xml > "$RESULTS/$label-dump.txt" 2>&1 || true
  $ADB pull /sdcard/window.xml "$RESULTS/$label.xml" > "$RESULTS/$label-pull.txt" 2>&1 || true
  $ADB exec-out screencap -p > "$RESULTS/$label.png" 2> "$RESULTS/$label-screen.txt" || true
}
find_button() {
  python3 - "$1" "$2" <<'PY'
import pathlib,re,sys,xml.etree.ElementTree as ET
p=pathlib.Path(sys.argv[1]);pattern=sys.argv[2]
if p.exists():
    try:
        root=ET.parse(p).getroot()
        for n in root.iter('node'):
            label=n.get('text','').strip()
            if (n.get('class')=='android.widget.Button'
                    and n.get('clickable')=='true' and n.get('enabled')=='true'
                    and re.search(pattern,label,re.I)):
                box=re.findall(r'\d+',n.get('bounds',''))
                if len(box)==4:
                    x1,y1,x2,y2=map(int,box)
                    if x2>x1 and y2>y1:
                        print((x1+x2)//2,(y1+y2)//2)
                        break
    except ET.ParseError:
        pass
PY
}
ios_setup_status() {
  python3 - "$1" <<'PY'
import pathlib,sys,xml.etree.ElementTree as ET
p=pathlib.Path(sys.argv[1])
try: nodes=list(ET.parse(p).getroot().iter('node'))
except (ET.ParseError,FileNotFoundError):
    print('UNREADABLE');sys.exit()
labels=[n.get('text','').strip() for n in nodes if n.get('text','').strip()]
if any(n.get('class')=='android.widget.Button' and n.get('text')=='Continue' and n.get('enabled')=='true' for n in nodes):
    print('IOS_READY')
elif 'Installing iOS' in labels:
    print('IOS_INSTALLING')
elif any('The download stopped' in x or 'download failed' in x.lower() for x in labels):
    print('IOS_FAILED')
elif any(n.get('class')=='android.widget.Button' and n.get('text')=='Download' for n in nodes):
    print('METERED_CONFIRMATION')
elif any(x.startswith('Download iOS (') for x in labels):
    print('DOWNLOAD_NOT_STARTED')
else:
    print('UNKNOWN')
PY
}
coords="$(find_button "$RESULTS/ipaengine-setup.xml" '^(Download iOS \(|Continue the download$)')"
if [ -z "$coords" ]; then
  echo "result=BLOCKED_NO_ENABLED_IOS_DOWNLOAD_BUTTON" >> "$OUTPUT"
  exit 1
fi
echo "ios_download_button_coords=$coords" >> "$OUTPUT"
$ADB logcat -c || true
$ADB shell input touchscreen tap $coords > "$RESULTS/tap-command.txt" 2>&1
sleep 3
capture_setup ios-after-tap
state="$(ios_setup_status "$RESULTS/ios-after-tap.xml")"
echo "ios_after_tap=$state" >> "$OUTPUT"
if [ "$state" = METERED_CONFIRMATION ]; then
  # IPAEngine intentionally asks once more when the connection is metered.
  confirm="$(find_button "$RESULTS/ios-after-tap.xml" '^Download$')"
  if [ -z "$confirm" ]; then
    echo "result=BLOCKED_METERED_CONFIRMATION_BUTTON" >> "$OUTPUT"
    exit 1
  fi
  $ADB shell input touchscreen tap $confirm
  echo "ios_metered_confirmed=true" >> "$OUTPUT"
  sleep 3
  capture_setup ios-after-confirm
  state="$(ios_setup_status "$RESULTS/ios-after-confirm.xml")"
  echo "ios_after_confirm=$state" >> "$OUTPUT"
fi
$ADB logcat -d -v threadtime -t 1600 > "$RESULTS/ios-initial-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity services ma7moud3ly.ipaengine > "$RESULTS/ios-initial-services.txt" 2>&1 || true
if [ "$state" = DOWNLOAD_NOT_STARTED ] || [ "$state" = UNREADABLE ] || [ "$state" = UNKNOWN ] || [ "$state" = IOS_FAILED ]; then
  echo "result=BLOCKED_IOS_INSTALL_STATE_$state" >> "$OUTPUT"
  exit 1
fi
echo "ios_install_begin_state=$state" >> "$OUTPUT"
mkdir -p "$RESULTS/checkpoints"

# Re-check every eight seconds; collect a screenshot every ~30 seconds.
# Publish at most seven additional in-run artifacts (the GitHub Actions
# limit is ten per job). Keep all remaining images in the final artifact.
if [ "$state" != IOS_READY ]; then
  for i in $(seq 1 150); do
    sleep 8
    capture_setup ios-current
    state="$(ios_setup_status "$RESULTS/ios-current.xml")"
    if (( i % 4 == 0 || i % 15 == 0 )); then
      cp "$RESULTS/ios-current.png" "$RESULTS/checkpoints/ios-$(printf '%03d' "$i").png" || true
      cp "$RESULTS/ios-current.xml" "$RESULTS/checkpoints/ios-$(printf '%03d' "$i").xml" || true
      echo "ios_checkpoint=$i state=$state" >> "$OUTPUT"
    fi
    if [ "$state" = IOS_READY ] || [ "$state" = IOS_FAILED ] || [ "$state" = DOWNLOAD_NOT_STARTED ]; then
      echo "ios_exit_state=$state checkpoint=$i" >> "$OUTPUT"
      break
    fi
  done
fi
capture_setup ios-result
$ADB logcat -d -v threadtime -t 6000 > "$RESULTS/ios-final-logcat.txt" 2>&1 || true
# Redroid's isolated test Android has no user data. Inspect the actual native
# installer log without modifying the APK or guest filesystem.
docker exec ipaengine-free-arm64 sh -c \
  'tail -n 400 /data/user/0/ma7moud3ly.ipaengine/files/fwprep.log' \
  > "$RESULTS/fwprep-tail.txt" 2> "$RESULTS/fwprep-log-error.txt" || true
if [ "$state" != IOS_READY ]; then
  echo "result=BLOCKED_IOS_INSTALL_STATE_$state" >> "$OUTPUT"
  exit 1
fi
echo "ios_installed=setup-continue-enabled" >> "$OUTPUT"

# Native ARM64 Redroid lacks a compatible host GPU. IPAEngine already
# supports an EMPTY "no-gpu" marker for its documented DEVELOPMENT-only
# CPU-rendering path (Gpu.cpuAllowed/Gpu.start). This is intentionally
# isolated to the ephemeral GitHub Android app files, not an APK/source fix.
# Test this existing path before concluding iOS itself cannot boot.
if ! docker exec -u 0 ipaengine-free-arm64 sh -c \
  'set -e; d=/data/user/0/ma7moud3ly.ipaengine/files; test -f "$d/root/sbin/launchd"; : > "$d/no-gpu"; test -f "$d/no-gpu"; ls -l "$d/no-gpu"' \
  > "$RESULTS/cpu-rendering-optin.txt" 2>&1; then
  echo "result=BLOCKED_CPU_RENDERING_OPTIN" >> "$OUTPUT"
  exit 1
fi
echo "cpu_rendering_optin=IPAEngine_documented_no-gpu_test_only" >> "$OUTPUT"


# The iOS installer is finished when setup enables Continue.
# The app must complete its own first-run flow before importing an IPA.
ui_capture ios-ready
if ! ui_tap "$RESULTS/ios-ready.xml" '^Continue$'; then
  echo "result=BLOCKED_NO_IOS_CONTINUE" >> "$OUTPUT"
  exit 1
fi
sleep 5
ui_capture ios-home
# A checkpoint is valid only after firmware installation reached Continue.
docker exec -u 0 ipaengine-free-arm64 sh -c \
  'test -f /data/user/0/ma7moud3ly.ipaengine/files/root/sbin/launchd && test -s /data/user/0/ma7moud3ly.ipaengine/files/ios.index.gz' || {
  echo "result=BLOCKED_IOS_FILES_INCOMPLETE" >> "$OUTPUT"; exit 1;
}
sudo touch "$STATE_MARKER"
echo "ios_setup_completed=true" >> "$OUTPUT"

fi

# Public independent 3D offline game: verify the complete IPA before importing.
GAME="Highway-Afterglow-WKWebView-latest-unsigned.ipa"
GAME_URL="https://raw.githubusercontent.com/triple6xseven/highway/ios-downloads/downloads/ios/$GAME"
# Keep the previously downloaded test game inside Android /data across runs.
# This is disposable public test content; no new external secrets or encryption.
if [ "$RESTORED" = true ] && docker exec -u 0 ipaengine-free-arm64 sh -c \
  'test -s /data/media/0/Download/Highway-Afterglow-WKWebView-latest-unsigned.ipa'; then
  echo "game_ipa_download_skipped=restored" >> "$OUTPUT"
else
if ! curl -fsSL --retry 3 --connect-timeout 15 --max-time 180 \
  -o "$RUNNER_TEMP/$GAME" "$GAME_URL" > "$RESULTS/game-download.txt" 2>&1; then
  echo "result=BLOCKED_GAME_DOWNLOAD" >> "$OUTPUT"
  exit 1
fi
if ! echo "53a44de2e807afaa10a81863c3bfef68e7e2b23acbb8f23a71b9baf97e57e56a  $RUNNER_TEMP/$GAME" \
  | sha256sum -c - > "$RESULTS/game-sha256.txt" 2>&1; then
  echo "result=BLOCKED_GAME_HASH_MISMATCH" >> "$OUTPUT"
  exit 1
fi
$ADB shell mkdir -p /sdcard/Download
$ADB push "$RUNNER_TEMP/$GAME" "/sdcard/Download/$GAME" > "$RESULTS/game-push.txt"

fi

# IPAEngine's import button uses ACTION_OPEN_DOCUMENT; obtain a content URI
# through the Android system picker, not an ungranted file:// path.
$ADB shell am start -n ma7moud3ly.ipaengine/dev.idroid.panel.HomeActivity \
  > "$RESULTS/ipaengine-home.txt" 2>&1 || true
sleep 5
ui_capture before-import
# If the OS prompt still appears, dismiss it before touching IPAEngine's button.
if ui_tap "$RESULTS/before-import.xml" '^(ALLOW|Allow)$'; then
  echo "android_notification_permission_confirmed=true" >> "$OUTPUT"
  sleep 2
  ui_capture before-import
fi
# Map the main navigation without changing any preferences or installed apps.
# If a label is not exposed, keep the screenshot for later visual investigation
# instead of guessing coordinates or making an unsafe tap.
if ui_tap "$RESULTS/before-import.xml" '^Settings
INSTALLED=false
GAME_UI="$RESULTS/before-import.xml"
if ui_find "$RESULTS/before-import.xml" 'Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
  INSTALLED=true
  echo "game_install_skipped=already_present" >> "$OUTPUT"
else
if ! ui_tap "$RESULTS/before-import.xml" 'Import IPA'; then
  echo "result=BLOCKED_IMPORT_BUTTON_UNAVAILABLE" >> "$OUTPUT"
  exit 1
fi
sleep 4
ui_capture picker-initial

# Android DocumentsUI may open in Recent, Downloads or its navigation drawer.
if ! ui_tap "$RESULTS/picker-initial.xml" 'Highway-Afterglow.*\.ipa'; then
  if ui_tap "$RESULTS/picker-initial.xml" '^Downloads?$'; then
    sleep 3
    ui_capture picker-downloads
  else
    # Look for the document picker navigation button.
    if ui_tap "$RESULTS/picker-initial.xml" 'Show roots|Navigate up|Open navigation drawer|Menu'; then
      sleep 2
      ui_capture picker-roots
      if ui_tap "$RESULTS/picker-roots.xml" '^Downloads?$'; then
        sleep 3
        ui_capture picker-downloads
      fi
    fi
  fi
  if ! ui_tap "$RESULTS/picker-downloads.xml" 'Highway-Afterglow.*\.ipa' 2>/dev/null; then
    ui_capture picker-unresolved
    echo "result=BLOCKED_GAME_NOT_VISIBLE_IN_DOCUMENT_PICKER" >> "$OUTPUT"
    exit 1
  fi
fi
sleep 3
ui_capture after-game-selection
# Redroid can show Android's one-time immersive-mode education dialog
# over IPAEngine. Dismiss only if the explicit GOT IT button is present.
if ui_tap "$RESULTS/after-game-selection.xml" '^GOT IT$'; then
  echo "android_immersive_dialog_dismissed=true" >> "$OUTPUT"
  sleep 2
  ui_capture after-game-selection
fi
# Multi-file picker sometimes requires confirming the selection.
if ui_tap "$RESULTS/after-game-selection.xml" '^Select$|^Open$'; then
  sleep 3
fi
echo "game_import_selected=true" >> "$OUTPUT"

# Do NOT equate the game's NAME in the installation progress dialog with
# an installed-app entry. This exact false positive made the prior CI run
# green while the installer was still blocked at 95%.
BOOT_ERRORS=0
for i in $(seq 1 36); do
  sleep 5
  ui_capture game-install-progress
  if ui_tap "$RESULTS/game-install-progress.xml" '^GOT IT$'; then
    echo "android_immersive_dialog_dismissed_during_import=true" >> "$OUTPUT"
    sleep 2
    ui_capture game-install-progress
  fi
  # "Installed" is the installer success title, not a game name.
  if ui_find "$RESULTS/game-install-progress.xml" '^Installed$' | grep -Eq '^[0-9]+ [0-9]+$'; then
    echo "game_install_dialog_reported_installed=true" >> "$OUTPUT"
    ui_tap "$RESULTS/game-install-progress.xml" '^Close$' || true
    sleep 3
    ui_capture game-install-progress
  fi
  # A game is installed only when the progress dialog has gone AND the app
  # appears as an actionable entry on IPAEngine's HomeActivity.
  if ! ui_find "$RESULTS/game-install-progress.xml" '^Installing$|^Installation failed$' | grep -Eq '^[0-9]+ [0-9]+$' &&
    ui_find "$RESULTS/game-install-progress.xml" '^Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
    INSTALLED=true
    break
  fi
  # Check the actual producer/consumer boot path before another long timeout.
  if (( i % 6 == 0 )); then
    docker exec -u 0 ipaengine-free-arm64 sh -c \
      'f=/data/user/0/ma7moud3ly.ipaengine/files/ikernel.log; test -f "$f" && grep -E "Library not loaded: .*/SpringBoard.framework/SpringBoard|ipa-launch.*signal 4" "$f" | tail -n 6' \
      > "$RESULTS/ios-guest-blocking-observations.txt" 2>&1 || true
    if [ -s "$RESULTS/ios-guest-blocking-observations.txt" ]; then
      BOOT_ERRORS=$((BOOT_ERRORS+1))
    fi
    if (( BOOT_ERRORS >= 2 )); then
      echo "game_install_blocked_by_repeated_guest_boot_errors=true" >> "$OUTPUT"
      break
    fi
  fi
done
  GAME_UI="$RESULTS/game-install-progress.xml"
fi
$ADB logcat -d -t 4000 > "$RESULTS/game-install-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-install-activity.txt" 2>&1 || true
# The logs of the LAZY STORE are needed to establish whether SpringBoard's
# missing framework is absent from the indexed root, or a failed fetch.
docker exec -u 0 ipaengine-free-arm64 sh -c '
  root=/data/user/0/ma7moud3ly.ipaengine/files
  for name in ikernel.log fwprep.log fwprep-job.log store.log store-fetch.log store-names.log store.progress; do
    f="$root/$name"
    if test -e "$f"; then echo "===== $name ($(wc -c < "$f") bytes)"; tail -n 160 "$f"; else echo "MISSING $name"; fi
  done
  echo "===== framework path and lazy-store metadata"
  for f in "$root/root/System/Library/PrivateFrameworks/SpringBoard.framework" \
           "$root/root/System/Library/PrivateFrameworks/SpringBoard.framework/SpringBoard" \
           "$root/root/System/Library/CoreServices/SpringBoard.app/SpringBoard" \
           "$root/store.sock" "$root/store.source" "$root/root.names.gz" "$root/root.names.idx"; do
    ls -ld "$f" 2>&1 || true
  done
  echo "===== installed bundle directories (names only)"
  find "$root/root/private/var/containers/Bundle/Application" -maxdepth 3 -name Info.plist -print 2>/dev/null | head -n 25
' > "$RESULTS/guest-debug-logs.txt" 2>&1 || true
if [ "$INSTALLED" != true ]; then
  echo "result=BLOCKED_GAME_INSTALL_NOT_CONFIRMED" >> "$OUTPUT"
  echo "Game did not appear in IPAEngine's installed-app list. See lazy-store and guest logs, not game-name-in-dialog." >> "$GITHUB_STEP_SUMMARY"
  exit 1
fi
echo "game_in_installed_app_list=true" >> "$OUTPUT"
ui_capture before-game-launch
GAME_UI="$RESULTS/before-game-launch.xml"
if ! ui_tap "$GAME_UI" 'Highway|Afterglow'; then
  echo "result=BLOCKED_GAME_LAUNCH_BUTTON" >> "$OUTPUT"
  exit 1
fi
echo "game_open_requested=true" >> "$OUTPUT"
sleep 20
ui_capture game-at-20s
# Try the existing start buttons, then capture two spaced follow-up screenshots.
# These are observations for human/AI analysis, not an automated gameplay verdict.
ui_tap "$RESULTS/game-at-20s.xml" '^Play$|^Start$|^Solo$|^Drive$' || true
$ADB shell input tap 540 1200 || true
sleep 30
ui_capture game-at-60s
$ADB shell input tap 800 1800 || true
sleep 10
ui_capture game-at-70s

# Collect the iOS-side producer/service evidence after the actual launch attempt.
docker exec -u 0 ipaengine-free-arm64 /system/bin/sh -c '
  root=/data/user/0/ma7moud3ly.ipaengine/files
  for name in ikernel.log fwprep.log fwprep-job.log store.log store-fetch.log store-names.log store.progress; do
    f="$root/$name"
    if test -e "$f"; then
      echo "===== $name (last 200 lines)"
      tail -n 200 "$f"
    else
      echo "MISSING $name"
    fi
  done
' > "$RESULTS/guest-after-game-launch.txt" 2>&1 || true
$ADB logcat -d -t 6000 > "$RESULTS/game-run-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-activities.txt" 2>&1 || true
$ADB shell dumpsys meminfo ma7moud3ly.ipaengine \
  > "$RESULTS/game-android-memory.txt" 2>&1 || true
$ADB shell dumpsys gfxinfo ma7moud3ly.ipaengine \
  > "$RESULTS/game-android-frames.txt" 2>&1 || true
$ADB shell top -b -n 1 -m 20 > "$RESULTS/game-processes.txt" 2>&1 || true
sha256sum "$RESULTS"/game-at-*.png > "$RESULTS/game-frame-hashes.txt" || true
# Refresh the screen index now that the game-loading screenshots exist.
build_ui_catalog

# Check that essential evidence exists, not whether the game is playable.
for capture in game-at-20s.png game-at-60s.png game-at-70s.png game-run-logcat.txt guest-after-game-launch.txt; do
  if [ ! -s "$RESULTS/$capture" ]; then
    echo "result=BLOCKED_EVIDENCE_CAPTURE_MISSING" >> "$OUTPUT"
    echo "missing_capture=$capture" >> "$OUTPUT"
    echo "::error::Missing required test evidence: $capture"
    exit 1
  fi
done
echo "result=EVIDENCE_CAPTURED_REVIEW_REQUIRED" >> "$OUTPUT"
echo "Launch and input were attempted. Screenshots, Android logs and post-launch guest logs were captured. **Game playability is not verified**; inspect the artifact." >> "$GITHUB_STEP_SUMMARY"
; then
  sleep 2
  ui_capture catalog-settings-top
  SETTINGS_XML="$RESULTS/catalog-settings-top.xml"
  for option in Theme Language Graphics; do
    case "$option" in
      Theme) screen=catalog-theme-options ;;
      Language) screen=catalog-language-options ;;
      Graphics) screen=catalog-graphics-options ;;
    esac
    if ui_tap "$SETTINGS_XML" "^$option$"; then
      sleep 2
      ui_capture "$screen"
      # View choices only. BACK dismisses the dialog without changing state.
      $ADB shell input keyevent KEYCODE_BACK || true
      sleep 1
      ui_capture catalog-settings-current
      SETTINGS_XML="$RESULTS/catalog-settings-current.xml"
    else
      echo "catalog_unavailable_option=$option" >> "$OUTPUT"
    fi
  done
  $ADB shell input swipe 540 1800 540 620 330 || true
  sleep 2
  ui_capture catalog-settings-bottom
  $ADB shell input keyevent KEYCODE_BACK || true
  sleep 2
  ui_capture catalog-home-return
else
  echo "catalog_unavailable_screen=Settings;see_before-import.png" >> "$OUTPUT"
  ui_capture catalog-home-return
fi

# The app menu contains Pin and Uninstall. Do NOT select either action.
if ui_tap "$RESULTS/catalog-home-return.xml" '^More for Highway Afterglow
INSTALLED=false
GAME_UI="$RESULTS/before-import.xml"
if ui_find "$RESULTS/before-import.xml" 'Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
  INSTALLED=true
  echo "game_install_skipped=already_present" >> "$OUTPUT"
else
if ! ui_tap "$RESULTS/before-import.xml" 'Import IPA'; then
  echo "result=BLOCKED_IMPORT_BUTTON_UNAVAILABLE" >> "$OUTPUT"
  exit 1
fi
sleep 4
ui_capture picker-initial

# Android DocumentsUI may open in Recent, Downloads or its navigation drawer.
if ! ui_tap "$RESULTS/picker-initial.xml" 'Highway-Afterglow.*\.ipa'; then
  if ui_tap "$RESULTS/picker-initial.xml" '^Downloads?$'; then
    sleep 3
    ui_capture picker-downloads
  else
    # Look for the document picker navigation button.
    if ui_tap "$RESULTS/picker-initial.xml" 'Show roots|Navigate up|Open navigation drawer|Menu'; then
      sleep 2
      ui_capture picker-roots
      if ui_tap "$RESULTS/picker-roots.xml" '^Downloads?$'; then
        sleep 3
        ui_capture picker-downloads
      fi
    fi
  fi
  if ! ui_tap "$RESULTS/picker-downloads.xml" 'Highway-Afterglow.*\.ipa' 2>/dev/null; then
    ui_capture picker-unresolved
    echo "result=BLOCKED_GAME_NOT_VISIBLE_IN_DOCUMENT_PICKER" >> "$OUTPUT"
    exit 1
  fi
fi
sleep 3
ui_capture after-game-selection
# Redroid can show Android's one-time immersive-mode education dialog
# over IPAEngine. Dismiss only if the explicit GOT IT button is present.
if ui_tap "$RESULTS/after-game-selection.xml" '^GOT IT$'; then
  echo "android_immersive_dialog_dismissed=true" >> "$OUTPUT"
  sleep 2
  ui_capture after-game-selection
fi
# Multi-file picker sometimes requires confirming the selection.
if ui_tap "$RESULTS/after-game-selection.xml" '^Select$|^Open$'; then
  sleep 3
fi
echo "game_import_selected=true" >> "$OUTPUT"

# Do NOT equate the game's NAME in the installation progress dialog with
# an installed-app entry. This exact false positive made the prior CI run
# green while the installer was still blocked at 95%.
BOOT_ERRORS=0
for i in $(seq 1 36); do
  sleep 5
  ui_capture game-install-progress
  if ui_tap "$RESULTS/game-install-progress.xml" '^GOT IT$'; then
    echo "android_immersive_dialog_dismissed_during_import=true" >> "$OUTPUT"
    sleep 2
    ui_capture game-install-progress
  fi
  # "Installed" is the installer success title, not a game name.
  if ui_find "$RESULTS/game-install-progress.xml" '^Installed$' | grep -Eq '^[0-9]+ [0-9]+$'; then
    echo "game_install_dialog_reported_installed=true" >> "$OUTPUT"
    ui_tap "$RESULTS/game-install-progress.xml" '^Close$' || true
    sleep 3
    ui_capture game-install-progress
  fi
  # A game is installed only when the progress dialog has gone AND the app
  # appears as an actionable entry on IPAEngine's HomeActivity.
  if ! ui_find "$RESULTS/game-install-progress.xml" '^Installing$|^Installation failed$' | grep -Eq '^[0-9]+ [0-9]+$' &&
    ui_find "$RESULTS/game-install-progress.xml" '^Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
    INSTALLED=true
    break
  fi
  # Check the actual producer/consumer boot path before another long timeout.
  if (( i % 6 == 0 )); then
    docker exec -u 0 ipaengine-free-arm64 sh -c \
      'f=/data/user/0/ma7moud3ly.ipaengine/files/ikernel.log; test -f "$f" && grep -E "Library not loaded: .*/SpringBoard.framework/SpringBoard|ipa-launch.*signal 4" "$f" | tail -n 6' \
      > "$RESULTS/ios-guest-blocking-observations.txt" 2>&1 || true
    if [ -s "$RESULTS/ios-guest-blocking-observations.txt" ]; then
      BOOT_ERRORS=$((BOOT_ERRORS+1))
    fi
    if (( BOOT_ERRORS >= 2 )); then
      echo "game_install_blocked_by_repeated_guest_boot_errors=true" >> "$OUTPUT"
      break
    fi
  fi
done
  GAME_UI="$RESULTS/game-install-progress.xml"
fi
$ADB logcat -d -t 4000 > "$RESULTS/game-install-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-install-activity.txt" 2>&1 || true
# The logs of the LAZY STORE are needed to establish whether SpringBoard's
# missing framework is absent from the indexed root, or a failed fetch.
docker exec -u 0 ipaengine-free-arm64 sh -c '
  root=/data/user/0/ma7moud3ly.ipaengine/files
  for name in ikernel.log fwprep.log fwprep-job.log store.log store-fetch.log store-names.log store.progress; do
    f="$root/$name"
    if test -e "$f"; then echo "===== $name ($(wc -c < "$f") bytes)"; tail -n 160 "$f"; else echo "MISSING $name"; fi
  done
  echo "===== framework path and lazy-store metadata"
  for f in "$root/root/System/Library/PrivateFrameworks/SpringBoard.framework" \
           "$root/root/System/Library/PrivateFrameworks/SpringBoard.framework/SpringBoard" \
           "$root/root/System/Library/CoreServices/SpringBoard.app/SpringBoard" \
           "$root/store.sock" "$root/store.source" "$root/root.names.gz" "$root/root.names.idx"; do
    ls -ld "$f" 2>&1 || true
  done
  echo "===== installed bundle directories (names only)"
  find "$root/root/private/var/containers/Bundle/Application" -maxdepth 3 -name Info.plist -print 2>/dev/null | head -n 25
' > "$RESULTS/guest-debug-logs.txt" 2>&1 || true
if [ "$INSTALLED" != true ]; then
  echo "result=BLOCKED_GAME_INSTALL_NOT_CONFIRMED" >> "$OUTPUT"
  echo "Game did not appear in IPAEngine's installed-app list. See lazy-store and guest logs, not game-name-in-dialog." >> "$GITHUB_STEP_SUMMARY"
  exit 1
fi
echo "game_in_installed_app_list=true" >> "$OUTPUT"
ui_capture before-game-launch
GAME_UI="$RESULTS/before-game-launch.xml"
if ! ui_tap "$GAME_UI" 'Highway|Afterglow'; then
  echo "result=BLOCKED_GAME_LAUNCH_BUTTON" >> "$OUTPUT"
  exit 1
fi
echo "game_open_requested=true" >> "$OUTPUT"
sleep 20
ui_capture game-at-20s
# Try the existing start buttons, then capture two spaced follow-up screenshots.
# These are observations for human/AI analysis, not an automated gameplay verdict.
ui_tap "$RESULTS/game-at-20s.xml" '^Play$|^Start$|^Solo$|^Drive$' || true
$ADB shell input tap 540 1200 || true
sleep 30
ui_capture game-at-60s
$ADB shell input tap 800 1800 || true
sleep 10
ui_capture game-at-70s

# Collect the iOS-side producer/service evidence after the actual launch attempt.
docker exec -u 0 ipaengine-free-arm64 /system/bin/sh -c '
  root=/data/user/0/ma7moud3ly.ipaengine/files
  for name in ikernel.log fwprep.log fwprep-job.log store.log store-fetch.log store-names.log store.progress; do
    f="$root/$name"
    if test -e "$f"; then
      echo "===== $name (last 200 lines)"
      tail -n 200 "$f"
    else
      echo "MISSING $name"
    fi
  done
' > "$RESULTS/guest-after-game-launch.txt" 2>&1 || true
$ADB logcat -d -t 6000 > "$RESULTS/game-run-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-activities.txt" 2>&1 || true
$ADB shell dumpsys meminfo ma7moud3ly.ipaengine \
  > "$RESULTS/game-android-memory.txt" 2>&1 || true
$ADB shell dumpsys gfxinfo ma7moud3ly.ipaengine \
  > "$RESULTS/game-android-frames.txt" 2>&1 || true
$ADB shell top -b -n 1 -m 20 > "$RESULTS/game-processes.txt" 2>&1 || true
sha256sum "$RESULTS"/game-at-*.png > "$RESULTS/game-frame-hashes.txt" || true

# Check that essential evidence exists, not whether the game is playable.
for capture in game-at-20s.png game-at-60s.png game-at-70s.png game-run-logcat.txt guest-after-game-launch.txt; do
  if [ ! -s "$RESULTS/$capture" ]; then
    echo "result=BLOCKED_EVIDENCE_CAPTURE_MISSING" >> "$OUTPUT"
    echo "missing_capture=$capture" >> "$OUTPUT"
    echo "::error::Missing required test evidence: $capture"
    exit 1
  fi
done
echo "result=EVIDENCE_CAPTURED_REVIEW_REQUIRED" >> "$OUTPUT"
echo "Launch and input were attempted. Screenshots, Android logs and post-launch guest logs were captured. **Game playability is not verified**; inspect the artifact." >> "$GITHUB_STEP_SUMMARY"
; then
  sleep 2
  ui_capture catalog-app-menu
  $ADB shell input keyevent KEYCODE_BACK || true
  sleep 1
else
  echo "catalog_unavailable_screen=app_menu;see_catalog-home-return.png" >> "$OUTPUT"
fi
build_ui_catalog
echo "ui_catalog=ui-catalog.md" >> "$OUTPUT"

# An installed game is preserved across runs; never reimport it unnecessarily.
INSTALLED=false
GAME_UI="$RESULTS/before-import.xml"
if ui_find "$RESULTS/before-import.xml" 'Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
  INSTALLED=true
  echo "game_install_skipped=already_present" >> "$OUTPUT"
else
if ! ui_tap "$RESULTS/before-import.xml" 'Import IPA'; then
  echo "result=BLOCKED_IMPORT_BUTTON_UNAVAILABLE" >> "$OUTPUT"
  exit 1
fi
sleep 4
ui_capture picker-initial

# Android DocumentsUI may open in Recent, Downloads or its navigation drawer.
if ! ui_tap "$RESULTS/picker-initial.xml" 'Highway-Afterglow.*\.ipa'; then
  if ui_tap "$RESULTS/picker-initial.xml" '^Downloads?$'; then
    sleep 3
    ui_capture picker-downloads
  else
    # Look for the document picker navigation button.
    if ui_tap "$RESULTS/picker-initial.xml" 'Show roots|Navigate up|Open navigation drawer|Menu'; then
      sleep 2
      ui_capture picker-roots
      if ui_tap "$RESULTS/picker-roots.xml" '^Downloads?$'; then
        sleep 3
        ui_capture picker-downloads
      fi
    fi
  fi
  if ! ui_tap "$RESULTS/picker-downloads.xml" 'Highway-Afterglow.*\.ipa' 2>/dev/null; then
    ui_capture picker-unresolved
    echo "result=BLOCKED_GAME_NOT_VISIBLE_IN_DOCUMENT_PICKER" >> "$OUTPUT"
    exit 1
  fi
fi
sleep 3
ui_capture after-game-selection
# Redroid can show Android's one-time immersive-mode education dialog
# over IPAEngine. Dismiss only if the explicit GOT IT button is present.
if ui_tap "$RESULTS/after-game-selection.xml" '^GOT IT$'; then
  echo "android_immersive_dialog_dismissed=true" >> "$OUTPUT"
  sleep 2
  ui_capture after-game-selection
fi
# Multi-file picker sometimes requires confirming the selection.
if ui_tap "$RESULTS/after-game-selection.xml" '^Select$|^Open$'; then
  sleep 3
fi
echo "game_import_selected=true" >> "$OUTPUT"

# Do NOT equate the game's NAME in the installation progress dialog with
# an installed-app entry. This exact false positive made the prior CI run
# green while the installer was still blocked at 95%.
BOOT_ERRORS=0
for i in $(seq 1 36); do
  sleep 5
  ui_capture game-install-progress
  if ui_tap "$RESULTS/game-install-progress.xml" '^GOT IT$'; then
    echo "android_immersive_dialog_dismissed_during_import=true" >> "$OUTPUT"
    sleep 2
    ui_capture game-install-progress
  fi
  # "Installed" is the installer success title, not a game name.
  if ui_find "$RESULTS/game-install-progress.xml" '^Installed$' | grep -Eq '^[0-9]+ [0-9]+$'; then
    echo "game_install_dialog_reported_installed=true" >> "$OUTPUT"
    ui_tap "$RESULTS/game-install-progress.xml" '^Close$' || true
    sleep 3
    ui_capture game-install-progress
  fi
  # A game is installed only when the progress dialog has gone AND the app
  # appears as an actionable entry on IPAEngine's HomeActivity.
  if ! ui_find "$RESULTS/game-install-progress.xml" '^Installing$|^Installation failed$' | grep -Eq '^[0-9]+ [0-9]+$' &&
    ui_find "$RESULTS/game-install-progress.xml" '^Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
    INSTALLED=true
    break
  fi
  # Check the actual producer/consumer boot path before another long timeout.
  if (( i % 6 == 0 )); then
    docker exec -u 0 ipaengine-free-arm64 sh -c \
      'f=/data/user/0/ma7moud3ly.ipaengine/files/ikernel.log; test -f "$f" && grep -E "Library not loaded: .*/SpringBoard.framework/SpringBoard|ipa-launch.*signal 4" "$f" | tail -n 6' \
      > "$RESULTS/ios-guest-blocking-observations.txt" 2>&1 || true
    if [ -s "$RESULTS/ios-guest-blocking-observations.txt" ]; then
      BOOT_ERRORS=$((BOOT_ERRORS+1))
    fi
    if (( BOOT_ERRORS >= 2 )); then
      echo "game_install_blocked_by_repeated_guest_boot_errors=true" >> "$OUTPUT"
      break
    fi
  fi
done
  GAME_UI="$RESULTS/game-install-progress.xml"
fi
$ADB logcat -d -t 4000 > "$RESULTS/game-install-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-install-activity.txt" 2>&1 || true
# The logs of the LAZY STORE are needed to establish whether SpringBoard's
# missing framework is absent from the indexed root, or a failed fetch.
docker exec -u 0 ipaengine-free-arm64 sh -c '
  root=/data/user/0/ma7moud3ly.ipaengine/files
  for name in ikernel.log fwprep.log fwprep-job.log store.log store-fetch.log store-names.log store.progress; do
    f="$root/$name"
    if test -e "$f"; then echo "===== $name ($(wc -c < "$f") bytes)"; tail -n 160 "$f"; else echo "MISSING $name"; fi
  done
  echo "===== framework path and lazy-store metadata"
  for f in "$root/root/System/Library/PrivateFrameworks/SpringBoard.framework" \
           "$root/root/System/Library/PrivateFrameworks/SpringBoard.framework/SpringBoard" \
           "$root/root/System/Library/CoreServices/SpringBoard.app/SpringBoard" \
           "$root/store.sock" "$root/store.source" "$root/root.names.gz" "$root/root.names.idx"; do
    ls -ld "$f" 2>&1 || true
  done
  echo "===== installed bundle directories (names only)"
  find "$root/root/private/var/containers/Bundle/Application" -maxdepth 3 -name Info.plist -print 2>/dev/null | head -n 25
' > "$RESULTS/guest-debug-logs.txt" 2>&1 || true
if [ "$INSTALLED" != true ]; then
  echo "result=BLOCKED_GAME_INSTALL_NOT_CONFIRMED" >> "$OUTPUT"
  echo "Game did not appear in IPAEngine's installed-app list. See lazy-store and guest logs, not game-name-in-dialog." >> "$GITHUB_STEP_SUMMARY"
  exit 1
fi
echo "game_in_installed_app_list=true" >> "$OUTPUT"
ui_capture before-game-launch
GAME_UI="$RESULTS/before-game-launch.xml"
if ! ui_tap "$GAME_UI" 'Highway|Afterglow'; then
  echo "result=BLOCKED_GAME_LAUNCH_BUTTON" >> "$OUTPUT"
  exit 1
fi
echo "game_open_requested=true" >> "$OUTPUT"
sleep 20
ui_capture game-at-20s
# Try the existing start buttons, then capture two spaced follow-up screenshots.
# These are observations for human/AI analysis, not an automated gameplay verdict.
ui_tap "$RESULTS/game-at-20s.xml" '^Play$|^Start$|^Solo$|^Drive$' || true
$ADB shell input tap 540 1200 || true
sleep 30
ui_capture game-at-60s
$ADB shell input tap 800 1800 || true
sleep 10
ui_capture game-at-70s

# Collect the iOS-side producer/service evidence after the actual launch attempt.
docker exec -u 0 ipaengine-free-arm64 /system/bin/sh -c '
  root=/data/user/0/ma7moud3ly.ipaengine/files
  for name in ikernel.log fwprep.log fwprep-job.log store.log store-fetch.log store-names.log store.progress; do
    f="$root/$name"
    if test -e "$f"; then
      echo "===== $name (last 200 lines)"
      tail -n 200 "$f"
    else
      echo "MISSING $name"
    fi
  done
' > "$RESULTS/guest-after-game-launch.txt" 2>&1 || true
$ADB logcat -d -t 6000 > "$RESULTS/game-run-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-activities.txt" 2>&1 || true
$ADB shell dumpsys meminfo ma7moud3ly.ipaengine \
  > "$RESULTS/game-android-memory.txt" 2>&1 || true
$ADB shell dumpsys gfxinfo ma7moud3ly.ipaengine \
  > "$RESULTS/game-android-frames.txt" 2>&1 || true
$ADB shell top -b -n 1 -m 20 > "$RESULTS/game-processes.txt" 2>&1 || true
sha256sum "$RESULTS"/game-at-*.png > "$RESULTS/game-frame-hashes.txt" || true

# Check that essential evidence exists, not whether the game is playable.
for capture in game-at-20s.png game-at-60s.png game-at-70s.png game-run-logcat.txt guest-after-game-launch.txt; do
  if [ ! -s "$RESULTS/$capture" ]; then
    echo "result=BLOCKED_EVIDENCE_CAPTURE_MISSING" >> "$OUTPUT"
    echo "missing_capture=$capture" >> "$OUTPUT"
    echo "::error::Missing required test evidence: $capture"
    exit 1
  fi
done
echo "result=EVIDENCE_CAPTURED_REVIEW_REQUIRED" >> "$OUTPUT"
echo "Launch and input were attempted. Screenshots, Android logs and post-launch guest logs were captured. **Game playability is not verified**; inspect the artifact." >> "$GITHUB_STEP_SUMMARY"
