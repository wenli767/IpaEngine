#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build pinned v0.11 host with diagnostics and the targeted upstream XR
# dual-source translator correction. Keep driver binaries, guest bundle and
# protocol unchanged; abort if the patch/runtime rebuild cannot be verified.
set -eu
TREE=$(cd "$1" && { pwd -W 2>/dev/null || pwd; })
# Stage only the pinned iDroid v0.11 GPU sources. Try the upstream XR
# dual-source patch against the exact pinned translator, never update the pin.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
(cd "$1" && bash scripts/gpu-sources.sh reims-vgpu metal2vulkan libadrenotools)
(cd "$1/work/src/metal2vulkan" &&
 patch --batch --forward --fuzz=0 -p1 <
 "$ROOT/tools/overlay/patches/ipa-v0322-m2v-xr.patch")
MSYS_NO_PATHCONV=1 docker run --rm -v "$TREE:/work" -w /work ipa-apk-builder sh -eu -c '
N=/opt/android-sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/linux-x86_64/bin
R=work/src/reims-vgpu
H=build/gpu/host
export RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo
# Build both patched Rust host library and its helper. GPU-host alone links
# the old runtime and cannot fix translator pipeline refusal.
(cd "$R" && rustup target add aarch64-linux-android)
bash scripts/build-gpu.sh lib
test -s build/gpu/dist/lib/libreims_vgpu.so
test -s build/gpu/dist/bin/reims-vgpu-compile
cp build/gpu/dist/lib/libreims_vgpu.so "$H/lib/libreims_vgpu.so"
cp build/gpu/dist/bin/reims-vgpu-compile "$H/bin/reims-vgpu-compile"
cp build/gpu/dist/LICENSES.txt "$H/LICENSES.txt"
test -s "$H/lib/libreims_vgpu.so"
test -s "$H/bin/gpu-host"
test -s "$H/bin/reims-vgpu-compile"
test -s build/gpu/driver/libidroid_vulkan.so
# The staged upstream adapter must remain byte-for-byte unchanged.
sha256sum build/gpu/driver/libidroid_vulkan.so > /tmp/ipa-v0320-adapter.sha256
# Match the upstream v0.11 build-host flags and link against the checksum-verified
# release APKs own library. Undefined new protocol/library symbols fail linking.
"$N/aarch64-linux-android33-clang++" -std=c++17 -O2 -g -Wall -Wextra -Werror -Wno-unused-parameter \
  -I "$R/crates/reims-vgpu-graphics/include" -I "$R/crates/reims-vgpu-c/include" \
  -I "$R/guest/kext/src" -I kernel gpu/host/gpu-host.cpp -o "$H/bin/gpu-host.new" \
  -L "$H/lib" -lreims_vgpu -lmediandk -lnativewindow -landroid -static-libstdc++ \
  -Wl,-rpath,"\$ORIGIN/../lib:\$ORIGIN"
"$N/llvm-readelf" -d "$H/bin/gpu-host.new" | grep -F "libreims_vgpu.so"
mv "$H/bin/gpu-host.new" "$H/bin/gpu-host"
sha256sum -c /tmp/ipa-v0320-adapter.sha256
'
