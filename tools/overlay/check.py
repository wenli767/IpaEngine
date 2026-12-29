"""Verify every override against the actual gitlink and archive, including new collisions."""
from pathlib import Path
import re
import subprocess

def git(*args):
    return subprocess.check_output(['git', *args], text=True).strip()

upstream = 'upstream/idroid'
pin = git('-C', upstream, 'rev-parse', 'HEAD')
if git('rev-parse', ':' + upstream) != pin:
    raise SystemExit('Submodule checkout differs from the staged gitlink')
blobs = {}
for entry in git('-C', upstream, 'ls-tree', '-r', pin).splitlines():
    meta, path = entry.split('\t', 1)
    blobs[path] = meta.split()[2]
expected = {'base': pin}
for file in Path('overlay').rglob('*'):
    if file.is_symlink():
        raise SystemExit(f'Unexpected overlay symlink: {file}')
    if not file.is_file():
        continue
    path = file.relative_to('overlay').as_posix()
    if path in blobs:
        expected[path] = blobs[path]
    if re.search(rb'^(?:<{7}|>{7}|\|{7})(?: |$)|^={7}$', file.read_bytes(), re.M):
        raise SystemExit(f'Unresolved merge: {path}')
locked = {}
for line in Path('overlay.lock').read_text().splitlines():
    if line.startswith('#'):
        continue
    path, sha = line.split('\t')
    if path in locked:
        raise SystemExit(f'Duplicate lock entry: {path}')
    locked[path] = sha
bad = sorted(p for p in expected.keys() | locked.keys() if expected.get(p) != locked.get(p))
if bad:
    raise SystemExit('Stale or missing override lock: ' + ', '.join(bad))
