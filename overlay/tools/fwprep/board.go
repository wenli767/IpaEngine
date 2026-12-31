// SPDX-License-Identifier: GPL-3.0-or-later

package main

import (
	"os"
	"path/filepath"

	"github.com/blacktop/go-plist"
)

// ipaBoardExe is app mode's system app (guest/board in IpaEngine), which the app installs.
const ipaBoardExe = "System/Library/CoreServices/IPABoard.app/ipa-board"

// ipaBoardServices are the Mach services SpringBoard's job keeps when it runs ipa-board.
var ipaBoardServices = []string{
	"PurpleSystemAppPort",
	"com.apple.frontboard.systemappservices",
	"com.apple.frontboard.workspace",
	"com.apple.UIKit.statusbarserver",
	"com.apple.UIKit.KeyboardManagement.hosted",
	"com.apple.SBUserNotification", // iOS's questions, such as whether the app may use the camera
}

// ipaBoardHeld are Mach services of daemons that are off, which ipa-board's job has instead. The
// services that use them look a missing one up again at once, without end, and with launchd keep
// three processors busy. ipa-board answers for com.apple.geod (startGeo in ipa-board.c); what is
// sent to the others stays unread.
var ipaBoardHeld = []string{
	"com.apple.aonsensed.xpc",        // asked for by locationd
	"com.apple.geod",                 // locationd
	"com.apple.pearld",               // backboardd: Face ID
	"com.apple.BTAudioHALPlugin.xpc", // audiomxd: Bluetooth sound
}

// ipaBoardJobs are the daemons that stay when app mode runs ipa-board: what an app uses. Each
// is a process, and Android 12 on stops an app's child processes beyond 32. The first group
// starts with iOS or with any app, the second when an app asks for it.
//
// Off, because every app would start them: com.apple.logd and logd_helper (logd does not run
// without it), com.apple.usernotificationsd, com.apple.accountsd, com.apple.geod, com.apple.nehelper,
// com.apple.UserEventAgent-System, com.apple.powerd, com.apple.fseventsd.
//
// gestaltJob stays only while gestaltCached is false.
var ipaBoardJobs = map[string]bool{
	"com.apple.SpringBoard":              true, // runs ipa-board
	"com.apple.backboardd":               true,
	"com.apple.runningboardd":            true,
	"com.apple.notifyd":                  true,
	"com.apple.distnoted.xpc.daemon":     true,
	"com.apple.cfprefsd.xpc.daemon":      true,
	"com.apple.configd":                  true,
	"com.apple.containermanagerd":        true,
	"com.apple.containermanagerd.system": true,
	"com.apple.mobile.usermanagerd":      true,
	"com.apple.mobile.keybagd":           true,
	"com.apple.MobileFileIntegrity":      true,
	"com.apple.lsd":                      true,
	"com.apple.lsd.system":               true,
	"com.apple.fontservicesd":            true,
	"com.apple.InputUI":                  true,
	"com.apple.TextInput.kbd":            true, // Standard keyboard Mach services; start on demand
	"com.apple.locationd":                true, // also turns the screen with the phone
	"com.apple.systemstatusd":            true, // locationd crashes without it
	"com.apple.nanoregistryd":            true, // locationd answers no app without it

	"com.apple.tccd":                           true,
	"com.apple.securityd":                      true,
	"com.apple.trustd":                         true,
	"com.apple.nsurlsessiond":                  true,
	"com.apple.mDNSResponder.reloaded":         true,
	"com.apple.audiomxd":                       true,
	"com.apple.mediaplaybackd":                 true,
	"com.apple.mediaparserd":                   true, // video and sound files, for mediaplaybackd
	"com.apple.videocodecd":                    true,
	"com.apple.cameracaptured":                 true,
	"com.apple.pasteboard.pasted":              true,
	"com.apple.iconservices.iconservicesagent": true,
	"com.apple.contactsd":                      true,
	"com.apple.coreservicesd":                  true,
	"com.apple.assetsd":                        true, // the photo library
	"com.apple.storekitd":                      true, // in-app purchases
	"com.apple.mobile.installd":                true,
	"com.apple.installcoordinationd":           true,
}

// gestaltJob writes gestaltCache: what MobileGestalt tells each process about the device, the
// screen's scale among it. Without both, UIKit takes the scale for 2. A start with the job
// takes about 5 s longer.
const gestaltJob = "com.apple.mobilegestalt.xpc"

const gestaltCache = "private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache" +
	"/Library/Caches/com.apple.MobileGestalt.plist"

// gestaltCached says whether gestaltCache is there, whole, and made by the root's iOS version.
func gestaltCached(root string) bool {
	b, err := os.ReadFile(filepath.Join(root, gestaltCache))
	if err != nil {
		return false
	}
	var cache struct {
		CacheVersion string
		CacheExtra   map[string]any
	}
	if _, err := plist.Unmarshal(b, &cache); err != nil || len(cache.CacheExtra) == 0 {
		return false
	}
	b, err = os.ReadFile(filepath.Join(root, "System/Library/CoreServices/SystemVersion.plist"))
	if err != nil {
		return false
	}
	var version struct{ ProductBuildVersion string }
	_, err = plist.Unmarshal(b, &version)
	return err == nil && version.ProductBuildVersion != "" && cache.CacheVersion == version.ProductBuildVersion
}

// ipaBoardHidden are what accessibility loads into the system app that ipa-board must not
// load: AXSpringBoardServerInstance (accessibility's server in SpringBoard) links
// SpringBoardUI, which throws in a process with SpringBoard's bundle ID. Accessibility loads
// it as a bundle, so it is not found without its folder. Each is kept beside its place under
// the name with hiddenSuffix.
var ipaBoardHidden = []string{
	"System/Library/PrivateFrameworks/AXSpringBoardServerInstance.framework",
}

const hiddenSuffix = ".ipa-board-off"

// ipaBoard says whether app mode runs ipa-board in SpringBoard's place: app mode is on and
// ipa-board is in the root.
func ipaBoard(root string) bool {
	if !appMode(root) {
		return false
	}
	_, err := os.Stat(filepath.Join(root, ipaBoardExe))
	return err == nil
}

// syncIPABoardBundles hides ipaBoardHidden while ipa-board runs and puts them back when it
// does not.
func syncIPABoardBundles(root string) error {
	hide := ipaBoard(root)
	for _, rel := range ipaBoardHidden {
		on, off := filepath.Join(root, rel), filepath.Join(root, rel+hiddenSuffix)
		from, to := off, on
		if hide {
			from, to = on, off
		}
		if _, err := os.Lstat(from); os.IsNotExist(err) {
			continue
		}
		if _, err := os.Lstat(to); err == nil {
			continue
		}
		if err := os.Rename(from, to); err != nil {
			return err
		}
	}
	return nil
}
