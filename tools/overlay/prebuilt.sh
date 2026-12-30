#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# prebuilt.sh IDROID.apk: unpacks the parts of an iDroid APK that need a Mac or the GPU
# toolchain to build (the GPU host and driver, the Metal bundles, the camera provider, the
# speaker and gamepad drivers, the guest daemons and the installer's share extension) into
# artifacts/, which stage.sh copies into the tree's build/, where build-apk.sh packs them.
# Use the APK of the iDroid release upstream/idroid pins. Other files in artifacts/ (the
# signing key, SpringBoard's entitlements) stay.
#   tools/overlay/prebuilt.sh IDROID.apk
set -e
APK=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
[ -f "$APK" ] || { echo "usage: prebuilt.sh IDROID.apk" >&2; exit 2; }
cd "$(dirname "$0")/../.."
pin=80bc3041164a58d7b3b6eb9b5d65a943c41d2015
[ "$(git -C upstream/idroid rev-parse HEAD)" = "$pin" ] || exit 1
digest=24910acee209668ed1f2d0231b12b81c36284d70987d97d02386e190ea5eb4fd
echo "$digest  $APK" | sha256sum -c -
mkdir -p artifacts
cd artifacts
rm -f .idroid-pin
T=idroid-apk
rm -rf "$T" && mkdir -p "$T"
unzip -q "$APK" -d "$T"
L=$T/lib/arm64-v8a
A=$T/assets

# section FROM TO: the APK's NOTICES.txt from the line "== FROM..." up to "== TO...".
section() {
  awk -v from="== $1" -v to="== $2" 'index($0, from) == 1 { on = 1 } index($0, to) == 1 { on = 0 } on' \
    "$A/NOTICES.txt"
}

# The GPU host and its library (jemalloc's license), and the Vulkan driver and its hooks
# (Mesa's, PanVK's and adrenotools' licenses).
rm -rf gpu/host gpu/driver gpu/bundle gpu/bundle-watch gpu/bundle-mac
mkdir -p gpu/host/bin gpu/host/lib gpu/driver
cp $L/libgpuhost.so gpu/host/bin/gpu-host
cp $L/libreims_vgpu_compile.so gpu/host/bin/reims-vgpu-compile
cp $L/libreims_vgpu.so gpu/host/lib/libreims_vgpu.so
section jemalloc Mesa > gpu/host/LICENSES.txt
for f in $L/*.so; do
  case $(basename "$f") in
  libikernel.so|libidroidpanel.so|libidroidrelay.so|libidroidkeygrab.so|libfwprep.so|libgpuhost.so|libreims_vgpu.so|libreims_vgpu_compile.so) ;;
  *) cp "$f" gpu/driver/ ;;
  esac
done
section Mesa RikkaApps > gpu/driver/LICENSES.txt
for f in gpu/host/LICENSES.txt gpu/driver/LICENSES.txt; do
  [ -s "$f" ] || { echo "prebuilt.sh: no licenses for $f in the APK's NOTICES.txt" >&2; exit 1; }
done
for b in gpu:bundle gpu-watch:bundle-watch gpu-mac:bundle-mac; do
  if [ -d "$A/${b%%:*}/reims-graphics.bundle" ]; then
    mkdir -p "gpu/${b#*:}" && cp -R "$A/${b%%:*}/reims-graphics.bundle" "gpu/${b#*:}/"
  fi
done

# Only release-matched guest components. Keep the universal daemon unchanged.
rm -rf camera guest-*
mkdir -p camera guest-audio guest-audio-mac guest-gamepad guest-installer/share guest-dns guest-location \
  guest-daemon guest-hooks guest-stopwatch guest-airplay
cp "$A/camera/ISP.mediacapture" "$A/daemons/idroid-camera-zoom.dylib" camera/
cp "$A/airplay/H264H7.videoencoder" guest-airplay/
cp -R "$A/audio/iDroidAudio.driver" guest-audio/
cp -R "$A/audio-mac/iDroidAudio.driver" guest-audio-mac/
cp -R "$A/gamepad/GamepadOutput.plugin" guest-gamepad/
cp "$A/daemons/idroid-daemon" guest-daemon/
cp "$A/daemons-tv/idroid-daemon" guest-daemon/idroid-daemon-tvos
for d in map-snapshot sensors airdrop status-bar; do
  cp "$A/daemons/idroid-$d.dylib" guest-installer/
done
for platform in ios tvos; do
  cp -R "$A/hooks-$platform" "guest-hooks/$platform"
done
cp -R "$A/native-clock-phone" "$A/native-clock-watch" guest-stopwatch/
cp "$A/daemons-mac/idroid-mac-input" guest-installer/
cp "$A/daemons-mac/idroid-dns" guest-dns/idroid-dns-mac
cp "$A/daemons-mac/idroid-location" guest-location/idroid-location-mac
cp -R "$A/share/Payload" guest-installer/share/
for f in gpu/host/bin/* gpu/host/lib/libreims_vgpu.so gpu/driver/libidroid_vulkan.so \
    gpu/driver/libvulkan_freedreno.so gpu/driver/libvulkan_panfrost.so \
    gpu/bundle/reims-graphics.bundle/reims-graphics guest-daemon/idroid-daemon \
    guest-hooks/ios/launchdhook-idroid.dylib guest-hooks/ios/SystemHook-idroid.dylib; do
  test -s "$f" || { echo "Missing $f" >&2; exit 1; }
done
test -f gpu/bundle/reims-graphics.bundle/wire-version-3
printf '%s\n' "$pin" > .idroid-pin
rm -rf "$T"
echo "prebuilt.sh: artifacts/ has iDroid's prebuilt parts from $(basename "$APK")"
