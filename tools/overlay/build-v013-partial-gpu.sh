#!/bin/sh
# Rebuild ONLY the iDroid v0.13 Android GPU host and translator with
# iDroid v0.14's partial IOSurface-map memory limit correction.
# The v0.13 XR shader translation series, v0.11 guest bundle/kernel,
# and the existing pinned Turnip driver are deliberately unchanged.
# Input: directory for ephemeral v0.13 source/build. Must not exist.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SOURCE=${1:?usage: build-v013-partial-gpu.sh SCRATCH_DIRECTORY}
[ ! -e "$SOURCE" ] || { echo "gpu-partial: scratch path already exists: $SOURCE" >&2; exit 1; }
case "$SOURCE" in /*) ;; *) echo "gpu-partial: scratch must be absolute" >&2; exit 1 ;; esac

# The official source and specific fix are immutable for this experiment.
TAG=v0.13.0
SOURCE_COMMIT=4303b0f16d2c339d9c2df44ad9711fa0fa5d4673
FIX_COMMIT=80bc3041164a58d7b3b6eb9b5d65a943c41d2015
PATCH_SHA=871084942fad1b469fbc6c06f6458c9deb40c68f
PATCH_NAME=graphics-allow-partial-memory_map-without-capping-ho.patch
git clone --quiet --depth 1 --branch "$TAG" https://github.com/tiann/iDroid.git "$SOURCE"
[ "$(git -C "$SOURCE" rev-parse HEAD)" = "$SOURCE_COMMIT" ] || {
    echo "gpu-partial: unexpected iDroid $TAG source" >&2; exit 1;
}
PATCH_PATH="$SOURCE/gpu/patches/reims-vgpu/$PATCH_NAME"
curl -fsSL --retry 3 --connect-timeout 30 \
  -o "$PATCH_PATH" "https://raw.githubusercontent.com/tiann/iDroid/$FIX_COMMIT/gpu/patches/reims-vgpu/$PATCH_NAME"
[ "$(git hash-object "$PATCH_PATH")" = "$PATCH_SHA" ] || {
    echo "gpu-partial: upstream memory-map patch checksum mismatch" >&2; exit 1;
}
grep -Fqx "$PATCH_NAME" "$SOURCE/gpu/patches/reims-vgpu/series" && {
    echo "gpu-partial: fix already included in source; refusing duplicate" >&2; exit 1;
}
printf '%s\n' "$PATCH_NAME" >> "$SOURCE/gpu/patches/reims-vgpu/series"

# The unmodified v0.13 GPU host sends a 1-GiB IOSurface-only RAM map and
# unintentionally clamps ALL GPU host memory to 1 GiB. Tell the patched
# reims-vgpu C API that this is a partial map; never alter that 1-GiB slab.
python3 - "$SOURCE/gpu/host/gpu-host.cpp" <<'PY'
import pathlib, sys
p = pathlib.Path(sys.argv[1])
s = p.read_text()
old = '    if (ram_size_) config.memory_map = &ram_map;'
new = ('    if (ram_size_) {\n'
       '      config.memory_map = &ram_map;\n'
       '      config.memory_map_is_partial = 1;\n'
       '    }')
if s.count(old) != 1 or 'config.memory_map_is_partial' in s:
    raise SystemExit('gpu-partial: unexpected v0.13 host source or repeated patch')
p.write_text(s.replace(old, new, 1))
PY

# Build against v0.13's pinned rust/Metal translation sources and exact
# official GPU patch lists. Do not compile another guest Metal bundle.
docker run --rm \
  -e RUSTUP_HOME=/opt/rustup -e CARGO_HOME=/opt/cargo \
  -e CARGO_BUILD_JOBS=2 \
  -v "$SOURCE:/src" -w /src ipa-apk-builder sh -euc '
    rustup toolchain install nightly-2026-11-03 --profile minimal
    rustup target add --toolchain nightly-2026-11-03 aarch64-linux-android
    bash scripts/gpu-sources.sh reims-vgpu metal2vulkan
    test -f work/src/reims-vgpu/crates/reims-vgpu-c/include/reims_vgpu.h
    grep -Fq "memory_map_is_partial" work/src/reims-vgpu/crates/reims-vgpu-c/include/reims_vgpu.h
    grep -Fq "(!config.memory_map_is_partial)" work/src/reims-vgpu/crates/reims-vgpu/src/graphics.rs
    grep -Fq "SEMANTICS_VERSION: u32 = 2530" work/src/metal2vulkan/crates/metal2vulkan/src/cache/mod.rs
    bash scripts/build-gpu.sh lib host
    test -s build/gpu/host/bin/gpu-host
    test -s build/gpu/host/bin/reims-vgpu-compile
    test -s build/gpu/host/lib/libreims_vgpu.so
  '

DEST="$ROOT/artifacts/gpu/host"
test -s "$ROOT/artifacts/gpu/bundle/reims-graphics.bundle/reims-graphics"
test -s "$ROOT/artifacts/gpu/driver/libvulkan_freedreno.so"
mkdir -p "$DEST/bin" "$DEST/lib"
install -m 755 "$SOURCE/build/gpu/host/bin/gpu-host" "$DEST/bin/gpu-host"
install -m 755 "$SOURCE/build/gpu/host/bin/reims-vgpu-compile" "$DEST/bin/reims-vgpu-compile"
install -m 644 "$SOURCE/build/gpu/host/lib/libreims_vgpu.so" "$DEST/lib/libreims_vgpu.so"
install -m 644 "$SOURCE/build/gpu/host/LICENSES.txt" "$DEST/LICENSES.txt"
test -s "$DEST/LICENSES.txt"
sha256sum "$DEST/bin/gpu-host" "$DEST/bin/reims-vgpu-compile" "$DEST/lib/libreims_vgpu.so"
echo "gpu-partial: v0.13 XR shader renderer retained; v0.14 partial-map limit fix built from pinned source"
