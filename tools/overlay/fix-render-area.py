#!/usr/bin/env python3
"""Fail-closed IPAEngine v0.4.1 fix for stale Vulkan render-area hints.

Run only on the *verified, pinned and patched* reims-vgpu source checkout
created by iDroid's gpu-sources.sh. Never edit upstream/idroid/ itself.

The v0.13 pre-scan adds a hint when a pass is bounded, but leaves an old hint
in a reused descriptor when a later pass is unbounded. Clearing before each
encoder avoids silently clipping later draws. The complete renderer/compile
helper must be rebuilt together; the released binaries do not contain this fix.
"""
from __future__ import annotations

import sys
from pathlib import Path

PATCHES = {
    "crates/reims-vgpu-vulkan/src/core/platform/descriptor.rs": (
        "    fn set_render_area_hint(&self, _hint: [u32; 4]) {}\n",
        "    fn set_render_area_hint(&self, _hint: [u32; 4]) {}\n"
        "    /// Called for each render encoder, including one whose bounds cannot be inferred.\n"
        "    fn clear_render_area_hint(&self) {}\n",
    ),
    "crates/reims-vgpu-vulkan/src/rt_platform/descriptor.rs": (
        "    fn set_render_area_hint(&self, hint: [u32; 4]) {\n"
        "        self.lock().render_area_hint = Some(hint);\n"
        "    }\n",
        "    fn set_render_area_hint(&self, hint: [u32; 4]) {\n"
        "        self.lock().render_area_hint = Some(hint);\n"
        "    }\n"
        "    fn clear_render_area_hint(&self) {\n"
        "        self.lock().render_area_hint = None;\n"
        "    }\n",
    ),
    "crates/reims-vgpu/src/graphics/decode/cmdbuf.rs": (
        "                if let Some(hint) = render_scissor_bounds(rest) {\n"
        "                    pass.set_render_area_hint(hint);\n"
        "                }\n",
        "                // Pass descriptors can be reused. A failed or unbounded scan must not\n"
        "                // keep the previous encoder's narrower render area.\n"
        "                pass.clear_render_area_hint();\n"
        "                if let Some(hint) = render_scissor_bounds(rest) {\n"
        "                    pass.set_render_area_hint(hint);\n"
        "                }\n",
    ),
}


def apply(root: Path) -> None:
    # Validate all three anchors first; no partially applied patch on failure.
    changes: list[tuple[Path, str]] = []
    for relative, (old, new) in PATCHES.items():
        path = root / relative
        original = path.read_text(encoding="utf-8")
        if original.count(old) != 1 or new in original:
            raise ValueError(f"{relative}: pinned source mismatch or patch already applied")
        changes.append((path, original.replace(old, new, 1)))
    for path, updated in changes:
        path.write_text(updated, encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: fix-render-area.py PATH_TO_PATCHED_REIMS_VGPU")
    try:
        apply(Path(sys.argv[1]))
    except (OSError, ValueError) as error:
        raise SystemExit(f"fix-render-area: {error}") from error
    print("fix-render-area: all three v0.13 scissor-hint anchors patched")
