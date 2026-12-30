#!/bin/sh
# build.sh: the app, out/ipa-engine.apk. It stages the tree (stage.sh), then builds ikernel,
# the app-mode launcher (ipa-launch), app mode's system app (IPABoard.app), the installer's
# library (ipa-register.dylib), fwprep and the APK in the ipa-apk-builder Docker image
# (tools/apk-builder/Dockerfile), with the Android NDK, SDK, Go and Java in it.
#
#   tools/overlay/build.sh            (APP_ID and APP_NAME as stage.sh takes them)
#
# Signing: with a keystore set, the APK is signed with it; without one, with the debug key in
# artifacts/debug.keystore, which the first build makes. local.properties at the root (git
# never tracks it) sets them, as Android projects do; an environment variable of the same
# meaning wins over it.
#   storeFile=path/to/release.jks       SIGN_KS        the keystore (.jks or .p12)
#   storePassword=...                   SIGN_KS_PASS   the keystore's password
#   keyAlias=release                    SIGN_ALIAS     the key (default: the keystore's only one)
#   keyPassword=...                     SIGN_KEY_PASS  the key's password (default storePassword)
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
# prop NAME: NAME's value in local.properties, with the file's backslash escapes undone.
prop() {
  [ -f "$ROOT/local.properties" ] || return 0
  sed -n "s/^[[:space:]]*$1[[:space:]]*[=:][[:space:]]*//p" "$ROOT/local.properties" | tail -1 |
    tr -d '\r' | sed -e 's/\\\(.\)/\1/g'
}
SIGN_KS=${SIGN_KS:-$(prop storeFile | tr '\\' /)}
SIGN_KS_PASS=${SIGN_KS_PASS:-$(prop storePassword)}
SIGN_ALIAS=${SIGN_ALIAS:-$(prop keyAlias)}
SIGN_KEY_PASS=${SIGN_KEY_PASS:-$(prop keyPassword)}
if [ -n "$SIGN_KS" ]; then
  command -v cygpath >/dev/null && SIGN_KS=$(cygpath -u "$SIGN_KS")
  # A relative path is from the root, where local.properties is.
  case $SIGN_KS in /*) ;; *) SIGN_KS=$ROOT/$SIGN_KS ;; esac
  [ -f "$SIGN_KS" ] || { echo "build.sh: no keystore $SIGN_KS" >&2; exit 1; }
  [ -n "$SIGN_KS_PASS" ] || { echo "build.sh: no storePassword (local.properties) or SIGN_KS_PASS" >&2; exit 1; }
fi
OUT=${OUT:-$ROOT/out}
export OUT
sh "$ROOT/tools/overlay/stage.sh"
APP_ID=${APP_ID:-dev.wenli767.ipaengine.experimental}
# The version: this repository's last tag ("v0.1.0" makes 0.1.0; 0.0 without one), with what
# came after it. The update check (UpdateCheck.compare) reads the numbers before the first
# "-", and whether a word follows it ("0.3.0-rc1", a test version). The code is the
# number of this repository's commits, which only grows.
VERSION_CODE=${VERSION_CODE:-$(git -C "$ROOT" rev-list --count HEAD)}
if [ -z "$VERSION_NAME" ]; then
  VERSION_NAME=$(git -C "$ROOT" describe --tags --match 'v[0-9]*' --dirty 2>/dev/null | sed 's/^v//')
  [ -n "$VERSION_NAME" ] || VERSION_NAME=0.0-$VERSION_CODE-g$(git -C "$ROOT" describe --always --exclude '*' --dirty)
fi
export VERSION_NAME VERSION_CODE
# Normal builds retain the pinned v0.11 host diagnostic rebuild.
# This explicitly scoped GPU compatibility experiment must keep the verified
# complete iDroid v0.13 prebuilt host/translator trio, not silently rebuild an
# older v0.11 host over it. No iOS guest bundle or kernel is replaced.
if [ "${IPA_USE_PINNED_V013_GPU:-0}" = 1 ]; then
  for file in \
      "$OUT/tree/build/gpu/host/bin/gpu-host" \
      "$OUT/tree/build/gpu/host/bin/reims-vgpu-compile" \
      "$OUT/tree/build/gpu/host/lib/libreims_vgpu.so"; do
    [ -s "$file" ] || { echo "build.sh: missing verified prebuilt GPU $file" >&2; exit 1; }
  done
  echo "build.sh: keeping verified upstream v0.13 GPU trio (no old-host rebuild)"
else
  sh "$ROOT/tools/overlay/build-gpu-host.sh" "$OUT/tree"
fi
# Docker takes Windows paths from Git Bash: pwd -W where there is one, and no path rewriting.
TREE=$(cd "$OUT/tree" && { pwd -W 2>/dev/null || pwd; })
MSYS_NO_PATHCONV=1 docker run --rm -e APP_ID="$APP_ID" -e VERSION_NAME -e VERSION_CODE -e ENTITLEMENTS \
  -v "$TREE:/work" -w /work ipa-apk-builder sh -c '
set -e
N=/opt/android-sdk/ndk/29.0.14206865
cmake -S . -B /tmp/b -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_TOOLCHAIN_FILE=$N/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-33 > /dev/null
cmake --build /tmp/b --target ikernel > /tmp/b.log 2>&1 || { grep -E "error" /tmp/b.log | head -20; exit 1; }
mkdir -p build/android
cp /tmp/b/ikernel build/android/ikernel
ANDROID_NDK=$N sh scripts/build-applaunch.sh > /tmp/al.log 2>&1 || { cat /tmp/al.log; exit 1; }
ANDROID_NDK=$N sh scripts/build-board.sh > /tmp/board.log 2>&1 || { cat /tmp/board.log; exit 1; }
ANDROID_NDK=$N sh scripts/build-register.sh > /tmp/register.log 2>&1 || { cat /tmp/register.log; exit 1; }
ANDROID_HOME=/opt/android-sdk sh scripts/build-apk.sh > /tmp/apk.log 2>&1 || { tail -20 /tmp/apk.log; exit 1; }
grep -E "build-apk.sh: (version|no )" /tmp/apk.log || true
'
# The signing key, kept for the next builds: an APK installs over another only with its key.
[ -f "$ROOT/artifacts/debug.keystore" ] || { mkdir -p "$ROOT/artifacts" && cp "$OUT/tree/build/debug.keystore" "$ROOT/artifacts/"; }
if [ -n "$SIGN_KS" ]; then
  # The passwords go to apksigner in the environment, never on a command line.
  SIGN_KEY_PASS=${SIGN_KEY_PASS:-$SIGN_KS_PASS}
  export SIGN_KS_PASS SIGN_KEY_PASS
  KSDIR=$(cd "$(dirname "$SIGN_KS")" && { pwd -W 2>/dev/null || pwd; })
  O=$(cd "$OUT" && { pwd -W 2>/dev/null || pwd; })
  MSYS_NO_PATHCONV=1 docker run --rm -e SIGN_KS_PASS -e SIGN_KEY_PASS -v "$KSDIR:/ks:ro" -v "$O:/o" \
    ipa-apk-builder sh -c '
set -e
BT=/opt/android-sdk/build-tools/$(ls /opt/android-sdk/build-tools | sort -V | tail -1)
$BT/apksigner sign --ks "/ks/$1" ${2:+--ks-key-alias "$2"} --ks-pass env:SIGN_KS_PASS \
  --key-pass env:SIGN_KEY_PASS --out /o/ipa-engine.apk /o/tree/build/apk/aligned.apk
$BT/apksigner verify --print-certs /o/ipa-engine.apk | grep -m2 -E "DN|SHA-256"
' sh "$(basename "$SIGN_KS")" "$SIGN_ALIAS"
else
  cp "$OUT/tree/build/apk/idroid.apk" "$OUT/ipa-engine.apk"
fi
echo "build.sh: $OUT/ipa-engine.apk"
