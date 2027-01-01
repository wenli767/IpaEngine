#!/usr/bin/env python3
"""Check repository Markdown paths and simple section fragments offline."""
import re
import subprocess
from pathlib import Path
from posixpath import normpath
from urllib.parse import unquote, urlsplit

tracked = set(subprocess.check_output(["git", "ls-files", "-z"], text=True).split("\0")) - {""}
dirs = {str(parent) for path in tracked for parent in Path(path).parents}
bad = []
checked = 0
for source in sorted(Path(p) for p in tracked if p.endswith(".md")):
    for raw in re.findall(r"\]\(([^ )]+)\)", source.read_text(encoding="utf-8")):
        ref = urlsplit(raw)
        if ref.scheme or ref.netloc:
            continue
        target = normpath(str(source.parent / unquote(ref.path))) if ref.path else str(source)
        checked += 1
        if target not in tracked | dirs:
            bad.append((source, raw))
        elif ref.fragment and target.endswith(".md"):
            text = Path(target).read_text(encoding="utf-8")
            headings = re.findall(r"^#+ (.*)$", text, re.M)
            anchors = {re.sub(r"[^\w -]", "", h.lower().strip()).replace(" ", "-") for h in headings}
            if unquote(ref.fragment) not in anchors:
                bad.append((source, raw))
for source, raw in bad:
    print(f"{source} -> {raw}")
print(f"{checked} relative references checked, {len(bad)} unresolved")
raise SystemExit(bool(bad))
