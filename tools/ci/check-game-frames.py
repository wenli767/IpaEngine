#!/usr/bin/env python3
"""Conservative visible-scene check for raw Android screencaps, not proof of gameplay.

Use Android `screencap` without -p: 12- or 16-byte LE header followed by
RGBX/RGBA/BGRA pixels. Reject unsupported formats rather than guessing.
"""
import struct
import sys
from pathlib import Path


def sample(path):
    data = Path(path).read_bytes()
    if len(data) < 16:
        raise ValueError("screenshot is empty or truncated")
    width, height, fmt = struct.unpack_from("<III", data)
    if not (240 <= width <= 4000 and 400 <= height <= 8000):
        raise ValueError("implausible screenshot dimensions")
    if fmt not in (1, 2, 5):  # RGBA_8888, RGBX_8888, BGRA_8888
        raise ValueError(f"unsupported Android pixel format {fmt}")
    header = next((n for n in (16, 12) if len(data) == n + width * height * 4), None)
    if header is None:
        raise ValueError("raw screenshot length does not match its pixel header")
    # Exclude system bars; sample the game viewport with a coarse, stable grid.
    out = []
    for y in range(height * 12 // 100, height * 76 // 100, 8):
        for x in range(width * 12 // 100, width * 88 // 100, 8):
            i = header + (y * width + x) * 4
            out.append(tuple(data[i:i + 3]))
    return width, height, out


def assess(first, second):
    w1, h1, a = sample(first)
    w2, h2, b = sample(second)
    if (w1, h1) != (w2, h2) or len(a) != len(b):
        raise ValueError("screenshots have incompatible dimensions")
    saturated = lambda rgb: max(rgb) >= 55 and max(rgb) - min(rgb) >= 30
    occupied_a = sum(map(saturated, a)) / len(a)
    occupied_b = sum(map(saturated, b)) / len(b)
    changed = sum(max(abs(c - d) for c, d in zip(p, q)) >= 40
                  for p, q in zip(a, b)) / len(a)
    # Two substantial scene-sized color images and substantial motion are
    # stronger evidence than a changed loading bar or tiny splash icon.
    credible = occupied_a >= 0.15 and occupied_b >= 0.15 and changed >= 0.08
    return occupied_a, occupied_b, changed, credible


def main():
    try:
        a, b, movement, credible = assess(sys.argv[1], sys.argv[2])
    except (IndexError, OSError, ValueError) as exc:
        print(f"frame_evidence_error={str(exc).replace(chr(10), ' ')}")
        return 1
    print(f"scene_color_fraction_60s={a:.4f}")
    print(f"scene_color_fraction_70s={b:.4f}")
    print(f"changed_viewport_fraction={movement:.4f}")
    print("frame_evidence=" + ("POSSIBLE_ACTIVE_SCENE_REVIEW_REQUIRED" if credible
                               else "NOT_CONFIRMED"))
    return 0 if credible else 1


if __name__ == "__main__":
    sys.exit(main())
