#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the v0.13-matched host and its diagnostics-enabled loader shim. Keep
# the release GPU runtime, driver binaries, guest bundle and protocol.
set -eu
TREE=$(cd "$1" && { pwd -W 2>/dev/null || pwd; })
# On the v0.4.1 branch we deliberately build a source-matched renderer and
# compiler together after the pinned GPU patch series. Other branches still
# use the unmodified, checksum-verified v0.13 release binaries.
if [ "${IPA_REBUILD_RENDERER:-0}" = 1 ]; then
  (cd "$1" && bash scripts/gpu-sources.sh reims-vgpu metal2vulkan libadrenotools)
  python3 "$(dirname "$0")/fix-render-area.py" "$1/work/src/reims-vgpu"
else
  (cd "$1" && bash scripts/gpu-sources.sh reims-vgpu libadrenotools)
fi
MSYS_NO_PATHCONV=1 docker run --rm -e IPA_REBUILD_RENDERER="${IPA_REBUILD_RENDERER:-0}" -v "$TREE:/work" -w /work ipa-apk-builder sh -eu -c '
N=/opt/android-sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/linux-x86_64/bin
R=work/src/reims-vgpu
H=build/gpu/host
test -s "$H/lib/libreims_vgpu.so"
test -s "$H/bin/gpu-host"
test -s "$H/bin/reims-vgpu-compile"
if [ "$IPA_REBUILD_RENDERER" = 1 ]; then
  export ANDROID_NDK=/opt/android-sdk/ndk/29.0.14206865
  export RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo
  # Rebuild only the renderer and matching shader compiler. Do not rebuild
  # or mix the guest Metal bundle, graphics protocol, Mesa or driver assets.
  (cd "$R" && rustup target add --toolchain nightly-2026-11-03 aarch64-linux-android)
  bash scripts/build-gpu.sh lib > /tmp/renderer-build.log 2>&1 ||
    { tail -n 100 /tmp/renderer-build.log; exit 1; }
  test -s build/gpu/dist/lib/libreims_vgpu.so
  test -s build/gpu/dist/bin/reims-vgpu-compile
  cp build/gpu/dist/lib/libreims_vgpu.so "$H/lib/libreims_vgpu.so"
  cp build/gpu/dist/bin/reims-vgpu-compile "$H/bin/reims-vgpu-compile"
  cat build/gpu/dist/LICENSES.txt >> "$H/LICENSES.txt"
  sha256sum "$H/lib/libreims_vgpu.so" "$H/bin/reims-vgpu-compile"
fi
# Match the upstream v0.13 build-host flags and link against the checksum-verified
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
cp -a gpu scripts "$S/"
mkdir -p "$S/work" "$S/build/gpu/driver"
ln -s /work/work/src "$S/work/src"
ANDROID_NDK=/opt/android-sdk/ndk/29.0.14206865 bash "$S/scripts/build-gpu.sh" shim
cp "$S/build/gpu/driver/libidroid_vulkan.so" build/gpu/driver/libidroid_vulkan.so
'
