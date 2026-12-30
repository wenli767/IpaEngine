#!/bin/sh
# Experimental: reuse the three MATCHED Android GPU binaries from the official
# iDroid v0.13.0 release, which contains the XR dual-source attachment-limit
# shader-blend fix. Keep the v0.11 kernel, guest graphics bundle, iOS firmware,
# local Turnip 27.0-devel, and all other IPAEngine components unchanged.
# THIS IS NOT AN ABI PROOF OR A DEVICE-TESTED FIX: both versions use RGFX wire 3;
# the actual GPU host and guest compatibility still needs S20 testing.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
TAG=v0.13.0
APK_SHA256=15ce45c1636adc0d69777b6eaf7499c42d876cc20ae7d689790e86d81407ef68
APK_URL="https://github.com/tiann/iDroid/releases/download/$TAG/iDroid-$TAG.apk"
DEST="$ROOT/artifacts/gpu/host"
test -s "$DEST/bin/gpu-host"
test -s "$DEST/bin/reims-vgpu-compile"
test -s "$DEST/lib/libreims_vgpu.so"
test -s "$ROOT/artifacts/gpu/driver/libvulkan_freedreno.so"
test -s "$ROOT/artifacts/gpu/bundle/reims-graphics.bundle/reims-graphics"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
curl -fsSL --retry 3 --connect-timeout 20 -o "$TMP/idroid13.apk" "$APK_URL"
printf '%s  %s\n' "$APK_SHA256" "$TMP/idroid13.apk" | sha256sum -c -
for name in libgpuhost.so libreims_vgpu.so libreims_vgpu_compile.so; do
    unzip -p "$TMP/idroid13.apk" "lib/arm64-v8a/$name" > "$TMP/$name"
    test -s "$TMP/$name" || { echo "v013-gpu: missing $name" >&2; exit 1; }
    readelf -h "$TMP/$name" | grep -Eq 'Class:.*ELF64' || exit 1
    readelf -h "$TMP/$name" | grep -Eq 'Machine:.*AArch64' || exit 1
    readelf -h "$TMP/$name" | grep -Eq 'Type:.*DYN' || exit 1
done
# Confirm the new runtime actually provides the older host's fundamental device API.
readelf -Ws "$TMP/libreims_vgpu.so" | grep -Eq 'rvg_graphics_device_create$' ||
    { echo 'v013-gpu: missing reims-vgpu graphics device ABI' >&2; exit 1; }
# Preserve licenses from the same release as the three native programs.
unzip -p "$TMP/idroid13.apk" assets/NOTICES.txt |
    awk '/^== jemalloc/{copy=1} /^== Mesa/{copy=0} copy' > "$TMP/LICENSES.txt"
test -s "$TMP/LICENSES.txt" || { echo 'v013-gpu: missing upstream license notices' >&2; exit 1; }
# Do not replace individual libraries unless all three have passed verification.
install -m 755 "$TMP/libgpuhost.so" "$DEST/bin/gpu-host"
install -m 755 "$TMP/libreims_vgpu_compile.so" "$DEST/bin/reims-vgpu-compile"
install -m 644 "$TMP/libreims_vgpu.so" "$DEST/lib/libreims_vgpu.so"
install -m 644 "$TMP/LICENSES.txt" "$DEST/LICENSES.txt"
# Stage.sh later copies these three to the Android build tree. The existing
# iOS guest bundle is intentionally untouched to preserve installed iOS data.
sha256sum "$DEST/bin/gpu-host" "$DEST/bin/reims-vgpu-compile" "$DEST/lib/libreims_vgpu.so"
echo "v013-gpu: official iDroid $TAG Android GPU trio installed, SHA256-pinned APK $APK_SHA256"
