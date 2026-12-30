#!/bin/sh
# Compile the patched gpu-host against the exact pinned reims-vgpu headers and
# release-matched Rust library. The iOS Metal bundle and wire remain v0.11.0.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${OUT:-$ROOT/out}
T=$OUT/tree
test -s "$T/build/gpu/host/lib/libreims_vgpu.so"
test -s "$T/build/gpu/host/bin/reims-vgpu-compile"
test -s "$T/build/gpu/host/LICENSES.txt"
test -f "$T/gpu/host/gpu-host.cpp"
# The source pin and all patches are explicitly resolved, not main's binaries.
(cd "$T" && bash scripts/gpu-sources.sh reims-vgpu metal2vulkan)
mkdir -p "$T/build/gpu/dist/lib" "$T/build/gpu/dist/bin" "$T/build/gpu/dist/include"
cp "$T/build/gpu/host/lib/libreims_vgpu.so" "$T/build/gpu/dist/lib/"
cp "$T/build/gpu/host/bin/reims-vgpu-compile" "$T/build/gpu/dist/bin/"
cp "$T/build/gpu/host/LICENSES.txt" "$T/build/gpu/dist/LICENSES.txt"
cp "$T/work/src/reims-vgpu/crates/reims-vgpu-c/include/reims_vgpu.h" "$T/build/gpu/dist/include/"
TREE=$(cd "$T" && { pwd -W 2>/dev/null || pwd; })
MSYS_NO_PATHCONV=1 docker run --rm -e RUSTUP_HOME=/opt/rustup -e CARGO_HOME=/opt/cargo \
  -v "$TREE:/work" -w /work ipa-apk-builder bash -ec \
  'rustup target add aarch64-linux-android && bash scripts/build-gpu.sh lib host'
test -s "$T/build/gpu/host/bin/gpu-host"
printf 'performance gpu-host rebuilt: '
sha256sum "$T/build/gpu/host/bin/gpu-host"
