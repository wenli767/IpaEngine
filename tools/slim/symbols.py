"""Writes recipes/symbols.profile: the symbol tables that iOS reads when an app makes a stack
trace (dladdr, for an error's text), of the libraries that apps' stacks go through, without what
app.profile has.

    python tools/slim/symbols.py SYSTEM.tar
"""
import bisect
import os
import struct
import sys

from index import index

PAGE = 16384
CACHE = "private/preboot/Cryptexes/OS/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64e"
RECIPES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "recipes")

LIBRARIES = """
CFNetwork Foundation CoreFoundation Network Security Combine
libboringssl.dylib libdispatch.dylib libsystem_pthread.dylib libsystem_c.dylib
libsystem_platform.dylib libsystem_kernel.dylib libsystem_blocks.dylib libsystem_malloc.dylib
libobjc.A.dylib libc++abi.dylib libc++.1.dylib libdyld.dylib libxpc.dylib libsqlite3.dylib
libswiftCore.dylib libswift_Concurrency.dylib libswiftDispatch.dylib
UIKitCore GraphicsServices QuartzCore FrontBoardServices BoardServices UpdateCycle Gestures
CoreAutoLayout RunningBoardServices SwiftUI SwiftUICore AttributeGraph
""".split()
# Most functions are named "<redacted>". The other names are taken of these only, whose public
# functions start nearly every stack; all libraries' would double the download.
NAMED = "CoreFoundation GraphicsServices UIKitCore libdispatch.dylib libc++abi.dylib libswift_Concurrency.dylib".split()


class Cache:
    """The dyld cache's files, inside the archive."""

    def __init__(self, tar):
        self.tar = open(tar, "rb")
        self.files = {}
        for name, at in index(tar).items():
            name = name.removeprefix("./").removeprefix("root/")
            if name.startswith(CACHE) and isinstance(at, list):
                self.files[name] = at
        self.maps = []
        for name in self.files:
            head = self.read(name, 0, 0x20)
            if head[:4] != b"dyld":
                continue
            at, count = struct.unpack_from("<II", head, 0x10)
            for i in range(count):
                va, size, off = struct.unpack("<QQQ", self.read(name, at + 32 * i, 24))
                self.maps.append((va, size, off, name))
        self.maps.sort()
        self.linkedit = next(n for n in self.files if n.endswith(".dyldlinkedit"))

    def read(self, name, off, n):
        base, size = self.files[name]
        self.tar.seek(base + off)
        return self.tar.read(min(n, size - off))

    def at(self, va, n):
        start, size, off, name = self.maps[bisect.bisect_right(self.maps, (va, 1 << 64)) - 1]
        assert start <= va < start + size
        return self.read(name, off + va - start, n)

    def images(self):
        """Each library's path and address."""
        at, count = struct.unpack("<II", self.read(CACHE, 0x1C0, 8))
        for i in range(count):
            va, _, _, path = struct.unpack("<QQQI", self.read(CACHE, at + 32 * i, 28))
            yield self.read(CACHE, path, 512).split(b"\0")[0].decode(), va

    def symtab(self, va):
        """symoff, nsyms and stroff of the library, in the linkedit file."""
        count, size = struct.unpack("<II", self.at(va + 16, 8))
        cmds, o = self.at(va + 32, size), 0
        for _ in range(count):
            cmd, n = struct.unpack_from("<II", cmds, o)
            if cmd == 2:  # LC_SYMTAB
                return struct.unpack_from("<III", cmds, o + 8)
            o += n
        return 0, 0, 0


def pages(cache):
    """The linkedit file's pages that a stack trace may read."""
    want, found = set(), set()
    for path, va in cache.images():
        name = path.split("/")[-1]
        if name not in LIBRARIES:
            continue
        found.add(name)
        symoff, nsyms, stroff = cache.symtab(va)
        if not nsyms:
            continue
        want.update(range(symoff // PAGE, (symoff + nsyms * 16 - 1) // PAGE + 1))
        uses = {}
        for strx, _, sect, _, _ in struct.iter_unpack("<IBBHQ", cache.read(cache.linkedit, symoff, nsyms * 16)):
            if sect == 1:  # __text
                uses[strx] = uses.get(strx, 0) + 1
        if name not in NAMED and uses:
            uses = [max(uses, key=uses.get)]
        want.update((stroff + strx) // PAGE for strx in uses)
    missing = set(LIBRARIES) - found
    if missing:
        sys.exit(f"not in the cache: {' '.join(sorted(missing))}")
    return want


def main(tar):
    cache = Cache(tar)
    file, want = "root/" + cache.linkedit, pages(cache)
    with open(os.path.join(RECIPES, "app.profile"), encoding="utf-8") as f:
        for line in f:
            name, off, n = line.rstrip("\n").split("\t")
            if name == file:
                want -= set(range(int(off) // PAGE, (int(off) + int(n) - 1) // PAGE + 1))
    runs = []
    for p in sorted(want):
        if runs and runs[-1][1] == p:
            runs[-1][1] = p + 1
        else:
            runs.append([p, p + 1])
    size = cache.files[cache.linkedit][1]
    with open(os.path.join(RECIPES, "symbols.profile"), "w", encoding="utf-8", newline="\n") as f:
        for a, b in runs:
            f.write(f"{file}\t{a * PAGE}\t{min(b * PAGE, size) - a * PAGE}\n")
    print(f"{len(runs)} runs, {len(want) * PAGE / 1e6:.1f} MB")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: symbols.py SYSTEM.tar")
    main(sys.argv[1])
