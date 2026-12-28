#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the v0.11-matched host and its diagnostics-enabled loader shim. Keep
# the release GPU runtime, driver binaries, guest bundle and protocol.
set -eu
TREE=$(cd "$1" && { pwd -W 2>/dev/null || pwd; })
# The pinned iDroid source script applies its pinned reims-vgpu patch series.
# This is a header checkout, not a new Rust/Metal build.
(cd "$1" && bash scripts/gpu-sources.sh reims-vgpu libadrenotools)
MSYS_NO_PATHCONV=1 docker run --rm -v "$TREE:/work" -w /work ipa-apk-builder sh -eu -c '
N=/opt/android-sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/linux-x86_64/bin
R=work/src/reims-vgpu
H=build/gpu/host
test -s "$H/lib/libreims_vgpu.so"
test -s "$H/bin/gpu-host"
test -s "$H/bin/reims-vgpu-compile"
# Match the upstream v0.11 build-host flags and link against the checksum-verified
# release APKs own library. Undefined new protocol/library symbols fail linking.
"$N/aarch64-linux-android33-clang++" -std=c++17 -O2 -g -Wall -Wextra -Werror -Wno-unused-parameter \
  -I "$R/crates/reims-vgpu-graphics/include" -I "$R/crates/reims-vgpu-c/include" \
  -I "$R/guest/kext/src" -I kernel gpu/host/gpu-host.cpp -o "$H/bin/gpu-host.new" \
  -L "$H/lib" -lreims_vgpu -lmediandk -lnativewindow -landroid -static-libstdc++ \
  -Wl,-rpath,"\$ORIGIN/../lib:\$ORIGIN"
"$N/llvm-readelf" -d "$H/bin/gpu-host.new" | grep -F "libreims_vgpu.so"
mv "$H/bin/gpu-host.new" "$H/bin/gpu-host"
# The upstream shim target also stages freshly built hook DSOs. Build in a
# separate staging tree so the verified release copies stay in the APK.
S=$(mktemp -d)
trap '''rm -rf "$S"''' EXIT
cp -a gpu scripts "$S/"
mkdir -p "$S/work" "$S/build/gpu/driver"
ln -s /work/work/src "$S/work/src"
ANDROID_NDK=/opt/android-sdk/ndk/29.0.14206865 bash "$S/scripts/build-gpu.sh" shim
cp "$S/build/gpu/driver/libidroid_vulkan.so" build/gpu/driver/libidroid_vulkan.so
'
