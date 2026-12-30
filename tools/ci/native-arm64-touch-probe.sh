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

# Start iOS only via the visible IPAEngine setup button; no fake success or
# bypass of missing CPU features, missing firmware assets, or blocked UI.
coords="$(python3 - "$RESULTS/ipaengine-setup.xml" <<'PY'
import pathlib,sys,re,xml.etree.ElementTree as ET
p=pathlib.Path(sys.argv[1])
if p.exists():
    root=ET.parse(p).getroot()
    for n in root.iter('node'):
        label=n.attrib.get('text','').strip()
        is_button=n.attrib.get('class')=='android.widget.Button' and n.attrib.get('clickable')=='true'
        if is_button and n.attrib.get('enabled')=='true' and (label.startswith('Download iOS (') or label=='Continue the download'):
            nums=re.findall(r'\d+',n.attrib.get('bounds',''))
            if len(nums)==4:
                x1,y1,x2,y2=map(int,nums)
                print((x1+x2)//2,(y1+y2)//2)
                break
PY
)"
if [ -z "$coords" ]; then
  echo "result=BLOCKED_IPAENGINE_IOS_SETUP_UI" >> "$OUTPUT"
  exit 1
fi
echo "selected_download_button_coords=$coords" >> "$OUTPUT"
$ADB shell input touchscreen tap $coords
echo "ios_download_tapped=true" >> "$OUTPUT"

# Short root-cause probe: distinguish click injection from metered dialog,
# service start, app crash, and background process restrictions.
SNAP="$RESULTS"
capture() {
  local label="$1"
  $ADB shell dumpsys activity activities > "$SNAP/$label-activities.txt" 2>&1 || true
  $ADB shell dumpsys activity services dev.wenli767.ipaengine.experimental \
    > "$SNAP/$label-services.txt" 2>&1 || true
  $ADB shell uiautomator dump /sdcard/window.xml > "$SNAP/$label-dump.txt" 2>&1 || true
  $ADB pull /sdcard/window.xml "$SNAP/$label.xml" > "$SNAP/$label-pull.txt" 2>&1 || true
  $ADB exec-out screencap -p > "$SNAP/$label.png" 2> "$SNAP/$label-screencap-error.txt" || true
  $ADB logcat -d -v threadtime -t 1300 > "$SNAP/$label-logcat.txt" 2>&1 || true
  echo "capture=$label" >> "$OUTPUT"
}
$ADB shell dumpsys connectivity > "$RESULTS/connectivity.txt" 2>&1 || true
$ADB shell wm size > "$RESULTS/display-size.txt" 2>&1 || true
$ADB shell dumpsys input > "$RESULTS/after-first-tap-input.txt" 2>&1 || true
sleep 3
capture after-first-tap
python3 - "$RESULTS/ipaengine-setup.xml" "$RESULTS/after-first-tap.xml" "$OUTPUT" <<'PY'
import pathlib,sys,xml.etree.ElementTree as ET
def labels(path):
    root=ET.parse(path).getroot()
    return [(n.get('text','').strip(),n.get('class',''),n.get('enabled','')) for n in root.iter('node') if n.get('text','').strip()]
before=labels(sys.argv[1])
after=labels(sys.argv[2])
p=pathlib.Path(sys.argv[3])
with p.open('a') as f:
    f.write(f"first_tap_ui_changed={before != after}\n")
    for t,cl,en in after:
        if t.strip():
            f.write(f"after_tap_label={t[:95]}\n")
PY

# IPAEngine explicitly asks again on a metered network. Respond to the
# confirmation only if it actually appears, never by blind coordinate.
confirmed=0
coords2="$(python3 - "$RESULTS/after-first-tap.xml" <<'PY'
import re,sys,xml.etree.ElementTree as ET
root=ET.parse(sys.argv[1]).getroot()
for n in root.iter('node'):
    text=n.get('text','').strip()
    if text=='Download' and n.get('enabled')=='true':
        q=re.findall(r'\d+',n.get('bounds',''))
        if len(q)==4:
            x1,y1,x2,y2=map(int,q);print((x1+x2)//2,(y1+y2)//2);break
PY
)"
if [ -n "$coords2" ]; then
  echo "metered_confirmation_visible=true" >> "$OUTPUT"
  $ADB shell input touchscreen tap $coords2
  confirmed=1
  sleep 3
  capture after-metered-confirm
fi
if [ "$confirmed" = 0 ]; then
  echo "metered_confirmation_visible=false" >> "$OUTPUT"
fi
$ADB shell dumpsys input > "$RESULTS/after-confirm-input.txt" 2>&1 || true

# A second click is justified only if no progress/dialog was observed.
if grep -q 'first_tap_ui_changed=False' "$OUTPUT" && [ "$confirmed" = 0 ]; then
  echo "retry_input=tap-touchscreen" >> "$OUTPUT"
  $ADB shell input touchscreen tap $coords
  sleep 4
  capture after-retry-touchscreen
fi
$ADB logcat -d -v threadtime -t 2500 > "$RESULTS/after-taps-logcat.txt" 2>&1 || true
# Avoid wasting 25 minutes until a real state transition is observed.
if grep -q 'first_tap_ui_changed=False' "$OUTPUT" &&
   ! grep -Eq 'metered_confirmation_visible=true|Installing iOS|Pause|Preparing iOS' "$OUTPUT"; then
  echo "result=BLOCKED_NO_UI_RESPONSE_TO_INPUT" >> "$OUTPUT"
  exit 1
fi
echo "result=TOUCH_INTERACTION_PROBED" >> "$OUTPUT"
exit 0
