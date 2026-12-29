#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Fail closed if the Android system image cannot install the ARM64 package.
set -eu
candidate=$(cd "$1" && pwd)
legacy=$(cd "$2" && pwd)
apk="$candidate/IpaEngine-v0.3.18.apk"
old=$(find "$legacy" -type f -name '*.apk')
test "$(printf '%s\n' "$old" | wc -l)" -eq 1
test -f "$old"
pkg=dev.wenli767.ipaengine.experimental
expected=ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb
bt=$(find "$ANDROID_HOME/build-tools" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -1)
for f in "$apk" "$old"; do
    "$bt/apksigner" verify --print-certs "$f" | grep -Ei "Signer( #1)?: certificate SHA-256 digest: $expected$"
    "$bt/aapt2" dump badging "$f" | grep -F "package: name='$pkg'"
done
"$bt/aapt2" dump badging "$old" | grep -F "versionCode='103114'"
code=$("$bt/aapt2" dump badging "$apk" | sed -n "s/.*versionCode='\([0-9]*\)'.*/\1/p" | head -1)
test "$code" -gt 103114
# Android's Google APIs system image must actually advertise ARM64 native bridge
# support. No emulated/source-only substitute is accepted if it does not.
img='system-images;android-35;google_apis;x86_64'
sdkmanager "$img" emulator platform-tools
echo no | avdmanager create avd -n ipa-upgrade -k "$img" --force
if test -e /dev/kvm && ! test -w /dev/kvm; then sudo chmod a+rw /dev/kvm; fi
emulator -avd ipa-upgrade -no-window -noaudio -no-snapshot -no-boot-anim -gpu swiftshader_indirect > emulator.log 2>&1 &
pid=$!
trap 'adb emu kill >/dev/null 2>&1 || true; kill "$pid" >/dev/null 2>&1 || true' EXIT INT TERM
timeout 180 adb wait-for-device
for i in $(seq 1 120); do
    test "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1 && break
    sleep 2
done
test "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1
adb shell getprop ro.product.cpu.abilist | grep -F arm64-v8a
adb install "$old"
adb shell run-as "$pkg" sh -c "'mkdir -p files && echo retained-v041 > files/ipa-upgrade-fixture'"
adb install -r "$apk"
test "$(adb shell run-as "$pkg" cat files/ipa-upgrade-fixture | tr -d '\r')" = retained-v041
adb shell dumpsys package "$pkg" | grep -F "versionCode=$code"
echo "Exact signed in-place APK upgrade preserved private data fixture."
