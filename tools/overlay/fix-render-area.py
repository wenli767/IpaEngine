#!/usr/bin/env python3
"""Apply a fail-closed, reversible conservative-render-area correction to iDroid v0.13.

The v0.13 scissor pre-scan may narrow the Vulkan render area even though its
correctness is unverified on the owner's Adreno/Turnip renderer. Each
ENCODER_BEGIN_RENDER creates a fresh descriptor, so clearing an old hint
cannot fix the observed path. For this candidate, use full pass reach by
default. IPA_RENDER_AREA_HINTS=1 restores upstream narrowing for a controlled
comparison. Never modify the pinned submodule itself.

The matching reims-vgpu library AND shader compiler must be rebuilt together.
"""

import sys
from pathlib import Path

PATCHES = {
    "crates/reims-vgpu/src/graphics/decode/cmdbuf.rs": (
        "                if let Some(hint) = render_scissor_bounds(rest) {\n"
        "                    pass.set_render_area_hint(hint);\n"
        "                }\n",
        "                // Conservative fallback for the v0.13 render-area narrowing regression\n"
        "                // under investigation. A fresh pass descriptor is created above; do not\n"
        "                // assume a stale hint caused the issue. Only opt in to upstream hints\n"
        "                // when deliberately comparing renderer correctness and throughput.\n"
        "                static IPA_RENDER_AREA_HINTS: std::sync::OnceLock<bool> =\n"
        "                    std::sync::OnceLock::new();\n"
        "                if *IPA_RENDER_AREA_HINTS.get_or_init(|| {\n"
        "                    std::env::var_os(\"IPA_RENDER_AREA_HINTS\").as_deref()\n"
        "                        == Some(std::ffi::OsStr::new(\"1\"))\n"
        "                }) {\n"
        "                    if let Some(hint) = render_scissor_bounds(rest) {\n"
        "                        pass.set_render_area_hint(hint);\n"
        "                    }\n"
        "                }\n",
    ),
}


def apply(root: Path) -> None:
    # Check all source anchors before writing. Mismatched source/second application
    # must fail rather than silently shipping an unpatched prebuilt renderer.
    changes = []
    for relative, (old, new) in PATCHES.items():
        path = root / relative
        content = path.read_text(encoding="utf-8")
        if content.count(old) != 1 or new in content:
            # Source-only context makes pinned-patch drift diagnosable in CI.
            lines = content.splitlines()
            hits = [i for i, line in enumerate(lines) if "render_scissor_bounds" in line or "set_render_area_hint" in line]
            context = " | ".join(f"{i + 1}: {lines[i].strip()}" for i in hits[:12])
            raise ValueError(f"{relative}: pinned source mismatch or already patched; anchors: {context}")
        changes.append((path, content.replace(old, new, 1)))
    for path, updated in changes:
        path.write_text(updated, encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: fix-render-area.py PATH_TO_PATCHED_REIMS_VGPU")
    try:
        apply(Path(sys.argv[1]))
    except (OSError, ValueError) as error:
        raise SystemExit(f"fix-render-area: {error}") from error
    print("fix-render-area: v0.13 upstream hints disabled by default; opt in with IPA_RENDER_AREA_HINTS=1")
