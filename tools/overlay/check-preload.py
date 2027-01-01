# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate the two optional prefetch windows against the packaged IPSW index."""
import gzip
from pathlib import Path
import sys

ios = Path(sys.argv[1])
names = {
    "root/System/Library/Fonts/CoreAddition/AppleColorEmoji-160px.ttc",
    "root/private/preboot/Cryptexes/OS/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64e.26.dyldreadonly",
}
mib = 1 << 20
remaining = {(name, i * mib, mib) for name in names for i in range(32)}
with gzip.open(ios / "index.gz", "rt") as index:
    for line in index:
        fields = line.rstrip("\n").split("\t")
        if fields[0] == "f" and int(fields[4]) >= 32 * mib:
            names.discard("root/" + fields[-1])
if names:
    sys.exit(f"Missing or too short in firmware index: {names}")
for line in (ios / "interaction.profile").read_text().splitlines():
    path, start, size = line.split("\t")
    remaining.remove((path, int(start), int(size)))
if remaining:
    sys.exit("Incomplete preload profile")
