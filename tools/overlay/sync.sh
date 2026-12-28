#!/bin/sh
# sync.sh REV: moves upstream/idroid to REV (a tag, a branch or a commit of iDroid) and merges
# upstream's changes into each override, three ways: the upstream version the override was
# made from (overlay.lock), the override, and REV's version.
#
#   tools/overlay/sync.sh origin/main
#   tools/overlay/sync.sh v1.0
#
# A file merged cleanly needs nothing more. A conflict is left in the override between
# <<<<<<< overlay and >>>>>>> upstream marks, which check.sh refuses: resolve it, then build.
# overlay.lock then names REV's versions.
set -e
[ $# -eq 1 ] || { echo "usage: sync.sh REV" >&2; exit 2; }
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
# The patch series is specifically matched to v0.11. Retire/review it before
# advancing the submodule rather than treating it as a full-file overlay.
if [ -f "$ROOT/tools/overlay/patches/idroid-3891.patch" ]; then
  echo "sync.sh: review/remove the v0.11 GPU-host trial patch series before repinning" >&2
  exit 1
fi
cd "$ROOT"
U=upstream/idroid
git -C $U fetch -q origin
new=$(git -C $U rev-parse "$1^{commit}")
old=$(awk -F'\t' '$1 == "base" { print $2 }' overlay.lock)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
{
  echo '# Upstream files that overlay/ replaces, each with the upstream blob it was made from.'
  echo '# tools/overlay/sync.sh merges upstream changes into them and rewrites this file.'
  printf 'base\t%s\n' "$new"
} > "$tmp/lock"
grep -v '^#' overlay.lock | while IFS="$(printf '\t')" read -r path blob; do
  [ "$path" = base ] && continue
  if ! git -C $U cat-file -e "$new:$path" 2>/dev/null; then
    echo "sync.sh: $path is gone upstream: its override stays; look at what replaced it" >&2
    printf '%s\t%s\n' "$path" "$blob" >> "$tmp/lock"
    continue
  fi
  now=$(git -C $U rev-parse "$new:$path")
  if [ "$now" != "$blob" ]; then
    git -C $U cat-file blob "$blob" > "$tmp/base"
    git -C $U cat-file blob "$now" > "$tmp/theirs"
    if git merge-file -L overlay -L "upstream $(echo "$old" | cut -c1-8)" -L upstream \
        "overlay/$path" "$tmp/base" "$tmp/theirs"; then
      echo "sync.sh: merged $path"
    else
      echo "sync.sh: CONFLICT in overlay/$path" >&2
    fi
  fi
  printf '%s\t%s\n' "$path" "$now" >> "$tmp/lock"
done
mv "$tmp/lock" overlay.lock
git -C $U checkout -q "$new"
echo "sync.sh: upstream/idroid at $(git -C $U log -1 --format='%h %ad %s' --date=short)"
grep -rl '^<<<<<<< overlay' overlay && { echo "sync.sh: resolve the conflicts above" >&2; exit 1; }
exit 0
