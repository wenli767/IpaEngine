#!/bin/sh
# stage.sh: makes out/tree, the tree the app is built from: iDroid as upstream/idroid pins it,
# overlay/ copied over it, and the app's own name and ID.
#
#   APP_ID    the installed package (default ma7moud3ly.ipaengine)
#   APP_NAME  the launcher's label and the name in the app's text (default "IpaEngine")
#   OUT       where the tree goes (default out/)
#
# The tree's build/ gets artifacts/, the parts built apart from the app (the GPU host and its
# drivers, iOS's daemons): see docs/overlay.md.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${OUT:-$ROOT/out}
APP_ID=${APP_ID:-ma7moud3ly.ipaengine}
APP_NAME=${APP_NAME:-IpaEngine}
T=$OUT/tree
cd "$ROOT"

sh tools/overlay/check.sh

rm -rf "$T"
mkdir -p "$T"
# The pinned commit's files only: nothing left over in the checkout gets in.
git -C upstream/idroid -c core.autocrlf=false archive HEAD | tar -x -C "$T"
# Rebase the frozen v0.13 IPAEngine edits onto the exact v0.14 upstream files.
# Fail visibly on overlapping edits; never mask new upstream changes with old copies.
BASE=$(awk '$1 == "base" {print $2}' overlay.lock)
PIN=$(git -C upstream/idroid rev-parse HEAD)
if [ "$BASE" = "$PIN" ]; then
  cp -R overlay/. "$T/"
else
  python3 tools/overlay/port-v014.py "$T"
fi
# The v0.13 allocator has its own upstream tests. Keep their extracted
# harness in step with the opt-in synchronous/deferred control.
(cd "$T" && patch --batch --forward --fuzz=0 -p1 < "$ROOT/tools/overlay/patches/block-test.patch")
for p in app web keyboard symbols; do cp "tools/slim/recipes/$p.profile" "$T/app/ios/"; done
if [ -d artifacts ]; then
  if [ -d artifacts/gpu ] || [ -d artifacts/guest-installer ]; then
    test "$(cat artifacts/.idroid-pin)" = "$(git -C upstream/idroid rev-parse HEAD)" ||
      { echo "Run prebuilt.sh with the pinned APK" >&2; exit 1; }
  fi
  mkdir -p "$T/build"
  cp -R artifacts/. "$T/build/"
fi

# The app's name, and every name that is the installed package or one Android keeps one of
# per phone (content authorities, intent actions, the settings' task, the GPU socket, the
# shortcuts' target, run-as in the device scripts), so that the app installs and runs beside
# iDroid. The classes keep iDroid's package (dev.idroid.panel, the Java code's and R's):
# build-apk.sh renames only the installed package, to APP_ID.
Q='"@\{0,1\}'  # a string's start, and the @ of an abstract socket's name
sed -i -e "s/android:label=\"iDroid\"/android:label=\"$APP_NAME\"/" \
       -e "/package=/!s/\"dev\.idroid\.panel\./\"$APP_ID./g" "$T/app/AndroidManifest.xml"
sed -i "s/targetPackage=\"dev\.idroid\.panel\"/targetPackage=\"$APP_ID\"/" "$T/app/res/xml/shortcuts.xml"
find "$T/app/src" -name '*.java' -exec sed -i \
  -e "s/\($Q\)dev\.idroid\.panel\([.\"]\)/\1$APP_ID\2/g" {} +
find "$T/scripts" "$T/gpu/perf" "$T/tools" -name '*.sh' -exec sed -i "s/dev\.idroid\.panel/$APP_ID/g" {} +
# The app's words name it APP_NAME, in every language. Kept: the iOS helpers' own names
# (iDroid Assistant, iDroid Clip, the iDroid helper), about_trademark, which is about iDroid,
# and ipa_settings_upstream, which credits it.
find "$T/app/res" -path '*/values*' -name '*.xml' -exec sed -i \
  -e '/name="about_trademark"/b' \
  -e '/name="ipa_settings_upstream"/b' \
  -e 's/iDroid \(Assistant\|Clip\|helper\)/@KEEP@\1/g' \
  -e "s/iDroid/$APP_NAME/g" \
  -e 's/@KEEP@/iDroid /g' {} +
# iDroid's version, for the settings: its tag without the "v", with what came after it.
UPSTREAM_VERSION=$(git -C upstream/idroid describe --tags --always | sed 's/^v//')
sed -i "s/\(name=\"upstream_version\"[^>]*>\)[^<]*/\1$UPSTREAM_VERSION/" "$T/app/res/values/strings-ipa.xml"
# A renamed string that names a class (a class of the app's, after the package) is wrong.
grep -rhoE "\"$APP_ID\.[A-Z][A-Za-z0-9_]*" "$T/app" | sort -u | while read -r s; do
  if [ -f "$T/app/src/dev/idroid/panel/${s##*.}.java" ]; then
    echo "stage.sh: $s names a class: add it to stage.sh's exceptions" >&2
    exit 1
  fi
done
echo "stage.sh: $T ($APP_ID, upstream $(git -C upstream/idroid rev-parse --short HEAD))"
