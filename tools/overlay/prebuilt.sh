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
mkdir -p artifacts
cd artifacts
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

# iOS's and macOS's side: drivers and daemons the app installs into the root.
rm -rf camera guest-audio guest-audio-mac guest-gamepad guest-installer guest-dns guest-location
mkdir -p camera guest-audio guest-audio-mac guest-gamepad guest-installer guest-dns guest-location
[ -f $A/camera/ISP.mediacapture ] && cp $A/camera/ISP.mediacapture camera/
[ -d $A/audio/iDroidAudio.driver ] && cp -R $A/audio/iDroidAudio.driver guest-audio/
[ -d $A/audio-mac/iDroidAudio.driver ] && cp -R $A/audio-mac/iDroidAudio.driver guest-audio-mac/
[ -d $A/gamepad/GamepadOutput.plugin ] && cp -R $A/gamepad/GamepadOutput.plugin guest-gamepad/
for d in idroid-installd idroid-pkgclient idroid-map-snapshot.dylib idroid-sensors.dylib; do
  [ -f $A/daemons/$d ] && cp $A/daemons/$d guest-installer/
done
[ -f $A/daemons-mac/idroid-mac-input ] && cp $A/daemons-mac/idroid-mac-input guest-installer/
[ -f $A/daemons/idroid-dns ] && cp $A/daemons/idroid-dns guest-dns/
[ -f $A/daemons/idroid-location ] && cp $A/daemons/idroid-location guest-location/
mkdir -p guest-daemon guest-hooks guest-stopwatch guest-airplay
cp "$A/daemons/idroid-daemon" guest-daemon/
cp "$A/daemons-tv/idroid-daemon" guest-daemon/idroid-daemon-tvos
cp "$A/daemons/idroid-camera-zoom.dylib" camera/
cp "$A/daemons/idroid-airdrop.dylib" "$A/daemons/idroid-status-bar.dylib" guest-installer/
cp "$A/daemons-mac/idroid-location" guest-location/idroid-location-mac
cp "$A/airplay/H264H7.videoencoder" guest-airplay/
for os in ios tvos; do mkdir -p "guest-hooks/$os"; cp "$A/hooks-$os/"*.dylib "guest-hooks/$os/"; done
cp -R "$A/native-clock-phone" "$A/native-clock-watch" guest-stopwatch/
[ -f $A/daemons-mac/idroid-dns ] && cp $A/daemons-mac/idroid-dns guest-dns/idroid-dns-mac
[ -d $A/share/Payload ] && mkdir -p guest-installer/share && cp -R $A/share/Payload guest-installer/share/
rm -rf "$T"
echo "prebuilt.sh: artifacts/ has iDroid's prebuilt parts from $(basename "$APK")"
