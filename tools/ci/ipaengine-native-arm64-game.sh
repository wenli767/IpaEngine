#!/usr/bin/env bash
# Single free native-ARM64 test gate for IPAEngine 0.3.22.
# Never download 11 GB of Apple firmware or run an IPA when Android cannot boot.
set -euo pipefail

RESULTS="${GITHUB_WORKSPACE:-$PWD}/native-arm64-results"
mkdir -p "$RESULTS"
OUTPUT="$RESULTS/capabilities.txt"
STATUS="unsupported"
REASONS=()
MIN_FREE_BYTES=3000000000
VERSION="0.3.22"
SOURCE="fa9d56aec5533b2b2570dce4b92394f404a41a41"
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
  printf 'android_apk_install=not_attempted\nios_firmware_download=not_attempted\n'
  printf 'ios_boot=not_attempted\ngame_install=not_attempted\ngame_run=not_attempted\n'
} > "$OUTPUT"

if [ "${#REASONS[@]}" -gt 0 ]; then
  printf 'result=BLOCKED\n' >> "$OUTPUT"
  printf '%s\n' "${REASONS[@]}" | sed 's/^/blocker=/' >> "$OUTPUT"
  {
    echo '### Free native ARM64 IPAEngine 0.3.22 game test'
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
# If the host has Binder, run Android 13 and use the exact tested v0.3.22 APK.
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

# Reuse exact existing signed v0.3.22; no build, signing credentials or releases.
mkdir -p "$RUNNER_TEMP/ipaengine-apk"
gh run download 52693817433 --repo "$GITHUB_REPOSITORY" --name IpaEngine-v0.3.22 --dir "$RUNNER_TEMP/ipaengine-apk" \
  > "$RESULTS/apk-download.txt"
python3 - "$RUNNER_TEMP/ipaengine-apk" <<'PY'
import pathlib,hashlib,re,sys
folder=pathlib.Path(sys.argv[1])
notes=(folder/"notes.md").read_text()
apk=folder/"IpaEngine-v0.3.22.apk"
m=re.search(r"(?m)^IPAEngine-Release: versionCode=103262 asset=IpaEngine-v0\.3\.22\.apk sha256=([0-9a-f]{64})$",notes)
if not m or hashlib.file_digest(apk.open("rb"),"sha256").hexdigest()!=m.group(1):
    raise SystemExit("v0.3.22 signed APK checksum verification failed")
PY
if ! $ADB install -r "$RUNNER_TEMP/ipaengine-apk/IpaEngine-v0.3.22.apk" > "$RESULTS/apk-install.txt" 2>&1; then
  echo "result=BLOCKED_APK_INSTALL" >> "$OUTPUT"
  exit 1
fi
# Android 13 requires first-run notification permission. Grant it through
# the system test shell before HomeActivity requests it, just as automated
# device test harnesses grant runtime permissions.
$ADB shell pm grant dev.wenli767.ipaengine.experimental android.permission.POST_NOTIFICATIONS \
  > "$RESULTS/notification-permission.txt" 2>&1 || true
# HomeActivity is the exported launcher; IPAEngine redirects to private setup.
$ADB shell am start -n dev.wenli767.ipaengine.experimental/dev.idroid.panel.HomeActivity \
  > "$RESULTS/ipaengine-launch.txt" 2>&1 || true
sleep 12
$ADB devices -l > "$RESULTS/adb-state.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/activities.txt" 2>&1 || true
$ADB shell dumpsys window > "$RESULTS/window.txt" 2>&1 || true
$ADB shell pidof dev.wenli767.ipaengine.experimental > "$RESULTS/app-pid.txt" 2>&1 || true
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
$ADB shell dumpsys activity services dev.wenli767.ipaengine.experimental > "$RESULTS/ios-initial-services.txt" 2>&1 || true
node tools/ci/live-checkpoint.cjs ios-after-tap "$RESULTS/ios-after-tap.png" "$RESULTS/ios-after-tap.xml" \
  > "$RESULTS/live-upload-log.txt" 2>&1 || true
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
    if (( i % 15 == 0 && i <= 105 )); then
      node tools/ci/live-checkpoint.cjs "ios-$(printf '%03d' "$i")" \
        "$RESULTS/ios-current.png" "$RESULTS/ios-current.xml" >> "$RESULTS/live-upload-log.txt" 2>&1 || true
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
  'tail -n 400 /data/user/0/dev.wenli767.ipaengine.experimental/files/fwprep.log' \
  > "$RESULTS/fwprep-tail.txt" 2> "$RESULTS/fwprep-log-error.txt" || true
if [ "$state" != IOS_READY ]; then
  echo "result=BLOCKED_IOS_INSTALL_STATE_$state" >> "$OUTPUT"
  exit 1
fi
echo "ios_installed=setup-continue-enabled" >> "$OUTPUT"

# The iOS installer is finished when setup enables Continue.
# The app must complete its own first-run flow before importing an IPA.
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
ui_capture ios-ready
if ! ui_tap "$RESULTS/ios-ready.xml" '^Continue$'; then
  echo "result=BLOCKED_NO_IOS_CONTINUE" >> "$OUTPUT"
  exit 1
fi
sleep 5
ui_capture ios-home
echo "ios_setup_completed=true" >> "$OUTPUT"

# Public independent 3D offline game: verify the complete IPA before importing.
GAME="Highway-Afterglow-WKWebView-latest-unsigned.ipa"
GAME_URL="https://raw.githubusercontent.com/triple6xseven/highway/ios-downloads/downloads/ios/$GAME"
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

# IPAEngine's import button uses ACTION_OPEN_DOCUMENT; obtain a content URI
# through the Android system picker, not an ungranted file:// path.
$ADB shell am start -n dev.wenli767.ipaengine.experimental/dev.idroid.panel.HomeActivity \
  > "$RESULTS/ipaengine-home.txt" 2>&1 || true
sleep 5
ui_capture before-import
# AOSP may still show the first-run notification prompt. It is a system
# permission gate covering IPAEngine's Import IPA button, not a game failure.
if ui_tap "$RESULTS/before-import.xml" '^(ALLOW|Allow)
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
# Multi-file picker sometimes requires confirming the selection.
if ui_tap "$RESULTS/after-game-selection.xml" '^Select$|^Open$'; then
  sleep 3
fi
echo "game_import_selected=true" >> "$OUTPUT"

# Watch the game's appearance in IPAEngine's own installed-app list.
INSTALLED=false
for i in $(seq 1 48); do
  sleep 5
  ui_capture game-install-progress
  if ui_find "$RESULTS/game-install-progress.xml" 'Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
    INSTALLED=true
    break
  fi
done
$ADB logcat -d -t 4000 > "$RESULTS/game-install-logcat.txt" 2>&1 || true
if [ "$INSTALLED" != true ]; then
  echo "result=BLOCKED_GAME_INSTALL_NOT_CONFIRMED" >> "$OUTPUT"
  exit 1
fi
echo "game_in_installed_app_list=true" >> "$OUTPUT"
if ! ui_tap "$RESULTS/game-install-progress.xml" 'Highway|Afterglow'; then
  echo "result=BLOCKED_GAME_LAUNCH_BUTTON" >> "$OUTPUT"
  exit 1
fi
echo "game_open_requested=true" >> "$OUTPUT"
sleep 20
ui_capture game-at-20s

# Exercise a minimal deterministic touch path and collect evidence at 60 s.
# A changing screen by itself does not establish successful WebGL gameplay.
ui_tap "$RESULTS/game-at-20s.xml" '^Play$|^Start$|^Solo$|^Drive$' || true
$ADB shell input tap 540 1200 || true
sleep 30
ui_capture game-at-60s
$ADB shell input tap 800 1800 || true
sleep 10
ui_capture game-at-70s
$ADB logcat -d -t 6000 > "$RESULTS/game-run-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-activities.txt" 2>&1 || true
$ADB shell dumpsys meminfo dev.wenli767.ipaengine.experimental \
  > "$RESULTS/game-android-memory.txt" 2>&1 || true
$ADB shell dumpsys gfxinfo dev.wenli767.ipaengine.experimental \
  > "$RESULTS/game-android-frames.txt" 2>&1 || true
$ADB shell top -b -n 1 -m 20 > "$RESULTS/game-processes.txt" 2>&1 || true
sha256sum "$RESULTS"/game-at-*.png > "$RESULTS/game-frame-hashes.txt"
echo "result=GAME_OPENED_AND_INPUT_EXERCISED_VISUAL_REVIEW_REQUIRED" >> "$OUTPUT"
echo "Game launch and input were attempted; inspect screenshots and logs before claiming playable 3D gameplay." >> "$GITHUB_STEP_SUMMARY"
; then
  echo "android_notification_permission_confirmed=true" >> "$OUTPUT"
  sleep 2
  ui_capture before-import
fi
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
# Multi-file picker sometimes requires confirming the selection.
if ui_tap "$RESULTS/after-game-selection.xml" '^Select$|^Open$'; then
  sleep 3
fi
echo "game_import_selected=true" >> "$OUTPUT"

# Watch the game's appearance in IPAEngine's own installed-app list.
INSTALLED=false
for i in $(seq 1 48); do
  sleep 5
  ui_capture game-install-progress
  if ui_find "$RESULTS/game-install-progress.xml" 'Highway|Afterglow' | grep -Eq '^[0-9]+ [0-9]+$'; then
    INSTALLED=true
    break
  fi
done
$ADB logcat -d -t 4000 > "$RESULTS/game-install-logcat.txt" 2>&1 || true
if [ "$INSTALLED" != true ]; then
  echo "result=BLOCKED_GAME_INSTALL_NOT_CONFIRMED" >> "$OUTPUT"
  exit 1
fi
echo "game_in_installed_app_list=true" >> "$OUTPUT"
if ! ui_tap "$RESULTS/game-install-progress.xml" 'Highway|Afterglow'; then
  echo "result=BLOCKED_GAME_LAUNCH_BUTTON" >> "$OUTPUT"
  exit 1
fi
echo "game_open_requested=true" >> "$OUTPUT"
sleep 20
ui_capture game-at-20s

# Exercise a minimal deterministic touch path and collect evidence at 60 s.
# A changing screen by itself does not establish successful WebGL gameplay.
ui_tap "$RESULTS/game-at-20s.xml" '^Play$|^Start$|^Solo$|^Drive$' || true
$ADB shell input tap 540 1200 || true
sleep 30
ui_capture game-at-60s
$ADB shell input tap 800 1800 || true
sleep 10
ui_capture game-at-70s
$ADB logcat -d -t 6000 > "$RESULTS/game-run-logcat.txt" 2>&1 || true
$ADB shell dumpsys activity activities > "$RESULTS/game-activities.txt" 2>&1 || true
$ADB shell dumpsys meminfo dev.wenli767.ipaengine.experimental \
  > "$RESULTS/game-android-memory.txt" 2>&1 || true
$ADB shell dumpsys gfxinfo dev.wenli767.ipaengine.experimental \
  > "$RESULTS/game-android-frames.txt" 2>&1 || true
$ADB shell top -b -n 1 -m 20 > "$RESULTS/game-processes.txt" 2>&1 || true
sha256sum "$RESULTS"/game-at-*.png > "$RESULTS/game-frame-hashes.txt"
echo "result=GAME_OPENED_AND_INPUT_EXERCISED_VISUAL_REVIEW_REQUIRED" >> "$OUTPUT"
echo "Game launch and input were attempted; inspect screenshots and logs before claiming playable 3D gameplay." >> "$GITHUB_STEP_SUMMARY"
