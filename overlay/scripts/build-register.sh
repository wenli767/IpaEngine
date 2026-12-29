#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Keep both slices and the original signed entitlements of the v0.13 daemon.
# fwprep attaches this helper only to its iOS job, never to every process.
set -eu
cd "$(dirname "$0")/.."
O=build/guest-installer
NAME=/usr/libexec/ipa-register.dylib
SRC=guest/installer/ipa-register.c
test -s build/guest-daemon/idroid-daemon || { echo "Missing unified daemon" >&2; exit 1; }
L="$O/ipa-register.new"
trap 'rm -f "$L" "$O/ipa-register.o"' EXIT
if command -v xcrun >/dev/null 2>&1; then
  xcrun -sdk iphoneos clang -arch arm64e -miphoneos-version-min=17.0 -O2 -Wall -dynamiclib \
    -install_name "$NAME" "$SRC" -o "$L"
  codesign -f -s - -i ipa-register "$L"
else
  CC=${CC:-$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang}
  LD=$(command -v ld64.lld || ls /usr/lib/llvm-*/bin/ld64.lld | tail -1)
  # iDroid runs iOS with pointer signing off, so plain arm64 code is right in an arm64e
  # process; the loader only wants the library marked arm64e.
  "$CC" -target arm64-apple-ios17.0 -O2 -Wall -fno-stack-protector -c "$SRC" -o "$O/ipa-register.o"
  "$LD" -dylib -arch arm64 -platform_version ios 17.0 27.0 -fixup_chains -install_name "$NAME" \
    -o "$L" "$O/ipa-register.o" guest/installer/libSystem.tbd
  python3 scripts/macho-edit.py arm64e "$L"
  rcodesign sign --binary-identifier ipa-register "$L"
fi
chmod 755 "$L"
mv "$L" "$O/ipa-register.dylib"
test -s "$O/ipa-register.dylib"
