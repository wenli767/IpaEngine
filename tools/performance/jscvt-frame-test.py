#!/usr/bin/env python3
"""Fail closed if the native FJCVTZS thunk touches Darwin's 128-byte red zone."""
import pathlib
import re

asm = (pathlib.Path(__file__).resolve().parents[2] /
       "overlay/kernel/jscvt_stub.S").read_text()
subs = re.findall(r"^\s*sub sp, sp, #(\d+)\s*$", asm, re.M)
adds = re.findall(r"^\s*add sp, sp, #(\d+)\s*$", asm, re.M)
assert len(subs) == 1 and len(adds) == 2 and all(x == subs[0] for x in adds)
frame = int(subs[0])
assert frame % 16 == 0 and frame >= 128 + 128 + 280
stores = []
for op, offset in re.findall(
        r"^\s*(stp|str) x\d+(?:, x\d+)?, \[sp, #(\d+)\]", asm, re.M):
    stores.append((int(offset), 16 if op == "stp" else 8))
assert len(stores) >= 19
assert min(offset for offset, size in stores) >= 128
assert max(offset + size for offset, size in stores) <= frame - 128, (
    "trampoline writes into guest's Darwin red zone"
)
assert asm.count("msr nzcv, x0") == 2
assert asm.count("msr fpsr, x0") == 2
assert asm.count("msr fpcr, x0") == 2
assert asm.count("ldp x18, x19, [sp, #272]") == 2
assert asm.count("ldr x30, [sp, #368]") == 2
print(f"FJCVTZS ABI/red-zone: {frame}-byte frame, max store "
      f"{max(offset + size for offset, size in stores)}, preserved 128-byte guest red zone")
