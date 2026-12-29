#!/usr/bin/env python3
"""Pure-host regressions for the pinned renderer scissor fix (no GPU needed)."""
import importlib.util
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("fix_render_area", HERE / "fix-render-area.py")
fix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fix)


class SourcePatchTest(unittest.TestCase):
    def make_fixture(self, root):
        for relative, (before, _) in fix.PATCHES.items():
            file = root / relative
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text("prefix\n" + before + "suffix\n", encoding="utf-8")

    def test_conservative_render_area_defaults_to_full_pass(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self.make_fixture(root)
            fix.apply(root)
            for relative, (before, after) in fix.PATCHES.items():
                data = (root / relative).read_text(encoding="utf-8")
                self.assertIn(after, data)
                self.assertEqual(data.count(after), 1)
                self.assertTrue(data.endswith("suffix\n"))
            cmdbuf = (root / "crates/reims-vgpu/src/graphics/decode/cmdbuf.rs").read_text()
            self.assertIn("IPA_RENDER_AREA_HINTS", cmdbuf)
            self.assertIn('std::ffi::OsStr::new("1")', cmdbuf)
            self.assertLess(cmdbuf.index("get_or_init("),
                            cmdbuf.index("pass.set_render_area_hint(hint);"))

    def test_unknown_pin_fails_without_partial_changes(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self.make_fixture(root)
            bad = root / "crates/reims-vgpu-vulkan/src/rt_platform/descriptor.rs"
            bad.write_text("different upstream\n", encoding="utf-8")
            before = {path: (root / path).read_bytes() for path in fix.PATCHES}
            with self.assertRaises(ValueError):
                fix.apply(root)
            self.assertEqual(before, {path: (root / path).read_bytes()
                                      for path in fix.PATCHES})

    def test_repeated_patch_fails_closed(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self.make_fixture(root)
            fix.apply(root)
            before = {path: (root / path).read_bytes() for path in fix.PATCHES}
            with self.assertRaises(ValueError):
                fix.apply(root)
            self.assertEqual(before, {path: (root / path).read_bytes()
                                      for path in fix.PATCHES})


if __name__ == "__main__":
    unittest.main()
