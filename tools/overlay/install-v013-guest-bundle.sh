#!/bin/sh
# Install ONLY the iOS phone's official iDroid v0.13 guest Metal bundle,
# matching the already-shipped iDroid v0.13 Android GPU host/translator.
# Input must be the immutable official v0.13.0 APK, verified below.
# Do not update the pinned v0.11 ikernel, Turnip, root or other guest assets.
set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
APK=${1:?usage: install-v013-guest-bundle.sh OFFICIAL-IDROID-v0.13.0.apk}
[ -f "$APK" ] || { echo "matched-guest: missing official APK" >&2; exit 1; }
APK=$(cd "$(dirname "$APK")" && pwd)/$(basename "$APK")
OFFICIAL_SHA=15ce45c1636adc0d69777b6eaf7499c42d876cc20ae7d689790e86d81407ef68
echo "$OFFICIAL_SHA  $APK" | sha256sum -c -

ASSET=assets/gpu/reims-graphics.bundle
if ! unzip -Z1 "$APK" | grep -Fxq "$ASSET/reims-graphics"; then
  echo "matched-guest: official APK lacks iOS phone's Metal executable" >&2
  exit 1
fi
target="$ROOT/artifacts/gpu/bundle/reims-graphics.bundle"
[ -s "$target/reims-graphics" ] || {
  echo "matched-guest: first stage the verified v0.3.28 APK (baseline)" >&2
  exit 1
}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
unzip -q "$APK" "$ASSET/*" -d "$scratch"
new="$scratch/$ASSET"
[ -s "$new/reims-graphics" ] || {
  echo "matched-guest: failed to extract official guest bundle" >&2
  exit 1
}
old_sha=$(sha256sum "$target/reims-graphics" | cut -d' ' -f1)
new_sha=$(sha256sum "$new/reims-graphics" | cut -d' ' -f1)
[ "$old_sha" != "$new_sha" ] || {
  echo "matched-guest: old v0.11 and matching v0.13 guest unexpectedly identical" >&2
  exit 1
}
# Replace the whole bundle as a unit; never mix files from different bundle releases.
rm -rf "$target"
cp -R "$new" "$target"
cmp "$new/reims-graphics" "$target/reims-graphics"
echo "matched-guest: v0.13 Metal bundle installed, previous guest=$old_sha matching guest=$new_sha"
