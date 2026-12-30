#!/bin/sh
# Replace only pinned iDroid's bundled Turnip with reviewed Mesa Android arm64 build.
# Source: nihui/mesa-turnip-android-driver release 26.3.3 (2026-12-22).
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
VERSION=26.3.3
ZIP_SHA256=d4e0d058e14a4973d39267cb6606de24ccbb6a171d425766613fb9bc48a16de0
URL="https://github.com/nihui/mesa-turnip-android-driver/releases/download/$VERSION/mesa-turnip-android-$VERSION.zip"
DEST="$ROOT/artifacts/gpu/driver"
[ -s "$DEST/libidroid_vulkan.so" ] || { echo 'install-turnip: missing pinned GPU shim; run prebuilt.sh first' >&2; exit 1; }
[ -s "$DEST/LICENSES.txt" ] || { echo 'install-turnip: missing pinned GPU license notices' >&2; exit 1; }
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
curl -fsSL --retry 3 --connect-timeout 20 -o "$TMP/driver.zip" "$URL"
printf '%s  %s\n' "$ZIP_SHA256" "$TMP/driver.zip" | sha256sum -c -
[ "$(unzip -Z1 "$TMP/driver.zip")" = libvulkan_freedreno.so ] || { echo 'install-turnip: unexpected archive entries' >&2; exit 1; }
unzip -p "$TMP/driver.zip" libvulkan_freedreno.so > "$TMP/libvulkan_freedreno.so"
readelf -h "$TMP/libvulkan_freedreno.so" | grep -Eq 'Class:.*ELF64' || { echo 'install-turnip: not ELF64' >&2; exit 1; }
readelf -h "$TMP/libvulkan_freedreno.so" | grep -Eq 'Machine:.*AArch64' || { echo 'install-turnip: not Android arm64' >&2; exit 1; }
readelf -h "$TMP/libvulkan_freedreno.so" | grep -Eq 'Type:.*DYN' || { echo 'install-turnip: not shared object' >&2; exit 1; }
if readelf -d "$TMP/libvulkan_freedreno.so" | grep -Eq 'NEEDED.*lib(c\+\+_shared|stdc\+\+)\.so'; then
    echo 'install-turnip: shared C++ runtime not provided by pinned iDroid' >&2
    exit 1
fi
if ! readelf -Ws "$TMP/libvulkan_freedreno.so" | grep -Eq '(vk_icdGetInstanceProcAddr|vkGetInstanceProcAddr|HAL_MODULE_INFO_SYM|HMI)'; then
    echo 'install-turnip: no Vulkan loader entry point' >&2
    exit 1
fi
install -m 644 "$TMP/libvulkan_freedreno.so" "$DEST/libvulkan_freedreno.so"
# Retain iDroid's existing notices for the unchanged shim, hooks, PanVK and other components.
cat >> "$DEST/LICENSES.txt" <<'NOTICE'

== Replacement Turnip: Mesa 26.3.3 (Android arm64, Adreno 6xx/7xx/8xx)
Project: https://gitlab.freedesktop.org/mesa/mesa
Redistributor/build: https://github.com/nihui/mesa-turnip-android-driver/releases/tag/26.3.3
Build source: https://github.com/nihui/mesa-turnip-android-driver/blob/master/.github/workflows/release.yml
The replacement is distributed under Mesa's MIT and other permissive source licenses.
The Android stub adaptation contains third-party MIT-licensed components including avs333.
MIT License:
Permission is hereby granted, free of charge, to any person obtaining a copy of this
software and associated documentation files (the "Software"), to deal in the Software
without restriction, including without limitation the rights to use, copy, modify,
merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to the following
conditions:
The above copyright notice and this permission notice shall be included in all copies
or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE
OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
NOTICE
sha256sum "$DEST/libvulkan_freedreno.so"
echo "install-turnip: replaced bundled driver with Mesa $VERSION; archive sha256 $ZIP_SHA256"
