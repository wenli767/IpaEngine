#!/usr/bin/env bash
# Single free native-ARM64 test gate for IPAEngine 0.3.22.
# Never download 11 GB of Apple firmware or run an IPA when Android cannot boot.
set -euo pipefail

RESULTS="${GITHUB_WORKSPACE:-$PWD}/native-arm64-results"
mkdir -p "$RESULTS"
OUTPUT="$RESULTS/capabilities.txt"
STATUS="unsupported"
REASONS=()
MIN_FREE_BYTES=50000000000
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
  REASONS+=("Free disk $FREE_BYTES bytes is below 50 GB needed for in-app iOS firmware setup")
fi
if [ "$RAM_KIB" -lt $((8 * 1024 * 1024)) ]; then
  REASONS+=("RAM below the recommended 8 GiB for iOS")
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

# This exact environment has never reached Android Binder + storage readiness.
# Do not silently fall back to upstream 0.14, x86 Android, a Linux-only
# iDroid Docker image, or an unverified IPA. A proper Android/0.3.22 game
# stage must be implemented and independently validated before it may run.
printf 'result=PREREQUISITES_AVAILABLE_BUT_GAME_STAGE_UNIMPLEMENTED\n' >> "$OUTPUT"
echo 'Prerequisites available, but no verified native ARM64 Android IPAEngine game harness exists.' \
  | tee -a "$OUTPUT" "${GITHUB_STEP_SUMMARY:-/dev/null}"
exit 1
