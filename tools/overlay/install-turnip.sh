#!/bin/sh
# Replace pinned iDroid's packaged Turnip with a digest-pinned Mesa 27.0-devel
# Android arm64 Turnip from bmdhacks/armsx2-turnip release axfl3-012.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
VERSION=axfl3-012
ZIP_SHA256=ae055b9936da6292eccdfe3d0b03e35f37ebe0b5916045637835d84d5358eee6
LIB_SHA256=6c78d1daaad817abfc099fb50d44acc0977966883cc0e0e2f2e4ac8faf92bfac
URL="https://github.com/bmdhacks/armsx2-turnip/releases/download/$VERSION/turnip-$VERSION-android.zip"
DEST="$ROOT/artifacts/gpu/driver"
[ -s "$DEST/libidroid_vulkan.so" ] || { echo 'install-turnip: missing pinned GPU shim; run prebuilt.sh first' >&2; exit 1; }
[ -s "$DEST/LICENSES.txt" ] || { echo 'install-turnip: missing pinned GPU license notices' >&2; exit 1; }
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
curl -fsSL --retry 3 --connect-timeout 20 -o "$TMP/driver.zip" "$URL"
printf '%s  %s\n' "$ZIP_SHA256" "$TMP/driver.zip" | sha256sum -c -
DRIVER_PATHS=$(unzip -Z1 "$TMP/driver.zip" | grep -E '(^|/)libvulkan_freedreno\.so$' || true)
[ "$(printf '%s\n' "$DRIVER_PATHS" | grep -c .)" -eq 1 ] || { echo 'install-turnip: expected exactly one freedreno library' >&2; exit 1; }
unzip -p "$TMP/driver.zip" "$DRIVER_PATHS" > "$TMP/libvulkan_freedreno.so"
printf '%s  %s\n' "$LIB_SHA256" "$TMP/libvulkan_freedreno.so" | sha256sum -c -
readelf -h "$TMP/libvulkan_freedreno.so" | grep -Eq 'Class:.*ELF64' || { echo 'install-turnip: not ELF64' >&2; exit 1; }
readelf -h "$TMP/libvulkan_freedreno.so" | grep -Eq 'Machine:.*AArch64' || { echo 'install-turnip: not Android arm64' >&2; exit 1; }
readelf -h "$TMP/libvulkan_freedreno.so" | grep -Eq 'Type:.*DYN' || { echo 'install-turnip: not a shared object' >&2; exit 1; }
if readelf -d "$TMP/libvulkan_freedreno.so" | grep -Eq 'NEEDED.*lib(c\+\+_shared|stdc\+\+)\.so'; then
    echo 'install-turnip: unexpected shared C++ runtime dependency' >&2
    exit 1
fi
if ! readelf -Ws "$TMP/libvulkan_freedreno.so" | grep -Eq '(vk_icdGetInstanceProcAddr|vkGetInstanceProcAddr|HAL_MODULE_INFO_SYM|HMI)'; then
    echo 'install-turnip: missing Android Vulkan loader entry point' >&2
    exit 1
fi
install -m 644 "$TMP/libvulkan_freedreno.so" "$DEST/libvulkan_freedreno.so"
cat >> "$DEST/LICENSES.txt" <<'NOTICE'

== Replacement Turnip: Mesa 27.0.0-devel (Android arm64; git-axfl3-012)
Project: https://gitlab.freedesktop.org/mesa/mesa
Redistributor: https://github.com/bmdhacks/armsx2-turnip/releases/tag/axfl3-012
Mesa source pin: cc5337883e
Android library SHA-256: 6c78d1daaad817abfc099fb50d44acc0977966883cc0e0e2f2e4ac8faf92bfac
This build contains Mesa code under MIT and other permissive source licenses.
MIT License:
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is furnished
to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
NOTICE
sha256sum "$DEST/libvulkan_freedreno.so"
echo "install-turnip: replacement Mesa 27.0.0-devel ($VERSION); archive SHA-256 $ZIP_SHA256"
