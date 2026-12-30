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
PATCH_PATH="$SOURCE/partial-memory-map-reference.patch"
curl -fsSL --retry 3 --connect-timeout 30 \
  -o "$PATCH_PATH" "https://raw.githubusercontent.com/tiann/iDroid/$FIX_COMMIT/gpu/patches/reims-vgpu/$PATCH_NAME"
[ "$(git hash-object "$PATCH_PATH")" = "$PATCH_SHA" ] || {
    echo "gpu-partial: upstream memory-map patch checksum mismatch" >&2; exit 1;
}
# The v0.14 patch's old blob is not present in pinned v0.13.
# First apply v0.13's official series, then adapt only its reviewed API semantics.
bash "$SOURCE/scripts/gpu-sources.sh" reims-vgpu metal2vulkan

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

# Adapt the v0.14 partial-memory-map change to v0.13's older C API.
# Strict source anchors refuse a changed upstream layout rather than guessing.
python3 - "$SOURCE/work/src/reims-vgpu" <<'PY'
from pathlib import Path
import re, sys
root = Path(sys.argv[1])

def edit(name, before, after):
    path = root / name
    body = path.read_text()
    n = body.count(before)
    if n != 1:
        raise SystemExit(f"gpu-partial: {name}: expected 1 anchor, found {n}")
    path.write_text(body.replace(before, after, 1))
    print(f"gpu-partial: adapted {name}", flush=True)

edit("crates/reims-vgpu-c/include/reims_vgpu.h",
     "  uint32_t loads_snapshot;\n} RvgGraphicsDeviceConfig;",
     "  uint32_t loads_snapshot;\n"
     "  // Non-VM host: map contains an IOSurface slab, not full guest RAM.\n"
     "  uint32_t memory_map_is_partial;\n} RvgGraphicsDeviceConfig;")
edit("crates/reims-vgpu-c/src/graphics.rs",
     "    pub loads_snapshot: u32,\n}",
     "    pub loads_snapshot: u32,\n"
     "    /// The mapped IOSurface slab is only a slice of guest memory: 0 or 1.\n"
     "    pub memory_map_is_partial: u32,\n}")
edit("crates/reims-vgpu-c/src/graphics.rs",
     "    let pool_host_memory = match c.pool_host_memory {",
     "    let memory_map_is_partial = match c.memory_map_is_partial {\n"
     "        0 => false,\n"
     "        1 => true,\n"
     "        _ => return refuse(RVG_ERR_INVALID_ARGUMENT),\n"
     "    };\n"
     "    let pool_host_memory = match c.pool_host_memory {")
edit("crates/reims-vgpu-c/src/graphics.rs",
     "        memory_map,\n        guest_arch,",
     "        memory_map,\n        memory_map_is_partial,\n        guest_arch,")
edit("crates/reims-vgpu/src/graphics.rs",
     "    pub memory_map: Option<MemoryMap>,\n    /// The guest's architecture",
     "    pub memory_map: Option<MemoryMap>,\n"
     "    /// A partial map supports in-place surface pages without capping all host memory.\n"
     "    pub memory_map_is_partial: bool,\n"
     "    /// The guest's architecture")
edit("crates/reims-vgpu/src/graphics.rs",
     "            let guest_ram = (config.memory_map.as_ref())",
     "            let guest_ram = (if config.memory_map_is_partial { None } else { config.memory_map.as_ref() })")
edit("crates/reims-vgpu-c/src/graphics/tests.rs",
     "        loads_snapshot: 0,\n    }",
     "        loads_snapshot: 0,\n        memory_map_is_partial: 0,\n    }")
harness = root / "crates/reims-vgpu-c/tests/c/harness.c"
body = harness.read_text()
pattern = r"(RvgGraphicsDeviceConfig\s+c\s*=\s*\{)([^}]*?)(\};)"
body, count = re.subn(
    pattern,
    lambda m: m.group(1) + m.group(2).rstrip().rstrip(",") + ", 0" + m.group(3),
    body, flags=re.S)
if not 4 <= count <= 15:
    raise SystemExit(f"gpu-partial: expected 4-15 C harness initializers, got {count}")
harness.write_text(body)
print(f"gpu-partial: extended {count} C ABI harness initializers", flush=True)
PY

# Build against v0.13's pinned rust/Metal translation sources and exact
# official GPU patch lists. Do not compile another guest Metal bundle.
docker run --rm \
  -e RUSTUP_HOME=/opt/rustup -e CARGO_HOME=/opt/cargo \
  -e CARGO_BUILD_JOBS=2 \
  -v "$SOURCE:/src" -w /src ipa-apk-builder sh -euc '
    echo "gpu-partial: start pinned Rust toolchain"
    rustup toolchain install nightly-2026-11-03 --profile minimal || { echo "gpu-partial: Rust toolchain install failed"; exit 1; }
    echo "gpu-partial: install Android ARM64 Rust target"
    rustup target add --toolchain nightly-2026-11-03 aarch64-linux-android || { echo "gpu-partial: ARM64 Rust target install failed"; exit 1; }
    echo "gpu-partial: check v0.13 patched source"
    test -f work/src/reims-vgpu/crates/reims-vgpu-c/include/reims_vgpu.h || { echo "gpu-partial: C header missing"; exit 1; }
    grep -Fq "memory_map_is_partial" work/src/reims-vgpu/crates/reims-vgpu-c/include/reims_vgpu.h || { echo "gpu-partial: C API patch missing"; exit 1; }
    grep -Fq "if config.memory_map_is_partial { None } else { config.memory_map.as_ref() }" work/src/reims-vgpu/crates/reims-vgpu/src/graphics.rs || { echo "gpu-partial: Rust memory map patch missing"; exit 1; }
    semantics=$(sed -n "s/^pub const SEMANTICS_VERSION: u32 = \([0-9][0-9]*\);$/\1/p" work/src/metal2vulkan/crates/metal2vulkan/src/cache/mod.rs)
    case "$semantics" in
      ""|*[!0-9]*) echo "gpu-partial: shader semantics version unreadable"; exit 1 ;;
    esac
    [ "$semantics" -ge 2530 ] || { echo "gpu-partial: XR shader semantics version $semantics below 2530"; exit 1; }
    echo "gpu-partial: XR shader semantics version $semantics, minimum 2530"
    echo "gpu-partial: source checks complete; compile native GPU host and library"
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
