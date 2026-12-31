// SPDX-License-Identifier: GPL-3.0-or-later

package main

import (
	"os"
	"path/filepath"
	"testing"

	"github.com/blacktop/go-plist"
)

func TestIPABoardJobs(t *testing.T) {
	job := func(label string) map[string]any { return map[string]any{"Label": label} }
	doc := func() map[string]any {
		return map[string]any{"LaunchDaemons": map[string]any{
			"a": job("com.apple.backboardd"), "b": job("com.apple.powerd"),
			"c": job("com.apple.SpringBoard"), "d": job("com.apple.remindd"),
			"e": job("com.apple.TextInput.kbd"),
		}}
	}
	for board, want := range map[bool]string{true: "ace", false: "abce"} {
		d := doc()
		pruneAppMode(d, board, false)
		got := ""
		for _, k := range []string{"a", "b", "c", "d", "e"} {
			if _, ok := d["LaunchDaemons"].(map[string]any)[k]; ok {
				got += k
			}
		}
		if got != want {
			t.Errorf("board %v: %s stay, want %s", board, got, want)
		}
	}
}

// ipa-board receives iOS's questions and has the names of ipaBoardHeld, whose daemons are off, and
// none of SpringBoard's other services.
func TestIPABoardServices(t *testing.T) {
	doc := map[string]any{"LaunchDaemons": map[string]any{"a": map[string]any{
		"Label":        "com.apple.SpringBoard",
		"MachServices": map[string]any{"com.apple.SBUserNotification": true, "com.apple.springboard.other": true},
	}}}
	pruneAppMode(doc, true, false)
	services := doc["LaunchDaemons"].(map[string]any)["a"].(map[string]any)["MachServices"].(map[string]any)
	if len(services) != 1+len(ipaBoardHeld) || services["com.apple.SBUserNotification"] != true {
		t.Errorf("services %v", services)
	}
	for _, name := range ipaBoardHeld {
		if services[name] != true {
			t.Errorf("%s is missing", name)
		}
	}
	for _, label := range []string{"com.apple.aonsensed", "com.apple.geod", "com.apple.biometrickitd.pearl", "com.apple.bluetoothd"} {
		if ipaBoardJobs[label] {
			t.Errorf("%s stays, and ipa-board has its service", label)
		}
	}
}

// mediaplaybackd plays an app's own video and sound files only with mediaparserd, which reads them.
func TestPlaybackJobs(t *testing.T) {
	for _, label := range []string{"com.apple.mediaplaybackd", "com.apple.mediaparserd", "com.apple.videocodecd", "com.apple.audiomxd"} {
		if !ipaBoardJobs[label] {
			t.Errorf("%s does not stay", label)
		}
	}
}

// MobileGestalt's daemon stays until its cache is there and is the root's iOS version's.
func TestGestaltJob(t *testing.T) {
	root := t.TempDir()
	write := func(rel string, v any) {
		t.Helper()
		b, err := plist.Marshal(v, plist.BinaryFormat)
		if err != nil {
			t.Fatal(err)
		}
		if raw, ok := v.([]byte); ok {
			b = raw
		}
		p := filepath.Join(root, rel)
		if err := os.MkdirAll(filepath.Dir(p), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, b, 0o644); err != nil {
			t.Fatal(err)
		}
	}
	cache := func(build string) map[string]any {
		return map[string]any{"CacheVersion": build, "CacheExtra": map[string]any{"scale": 3}}
	}
	const xpc = "System/Library/xpc/launchd.plist"
	write("System/Library/CoreServices/SystemVersion.plist", map[string]any{"ProductBuildVersion": "24B156", "ProductName": "iPhone OS"})
	write(appModeFile, []byte("-"))
	write(ipaBoardExe, []byte("x"))
	write(xpc, map[string]any{"LaunchDaemons": map[string]any{
		"a": map[string]any{"Label": "com.apple.assistantd", "MachServices": map[string]any{"assistant": true}, "RunAtLoad": true},
		"s": map[string]any{"Label": "com.apple.corespeechd", "MachServices": map[string]any{"speech": true}, "KeepAlive": true},
		"d": map[string]any{"Label": "com.apple.assetsubscriptiond"},
		"k": map[string]any{
			"Label": "com.apple.TextInput.kbd",
			"ProgramArguments": []any{"/System/Library/TextInput/kbd"},
			"MachServices": map[string]any{"com.apple.TextInput": true, "com.apple.TextInput.preferences": true},
			"RunAtLoad": true, "KeepAlive": true, "LaunchEvents": map[string]any{"on-demand": true},
		},
		"g": map[string]any{"Label": gestaltJob, "MachServices": map[string]any{gestaltJob: true}},
		"b": map[string]any{"Label": "com.apple.backboardd"},
		"p": map[string]any{"Label": "com.apple.powerd"},
	}})
	speech := false
	check := func(when string, want bool) {
		t.Helper()
		if err := pruneKeyboardCache(root, speech); err != nil {
			t.Fatal(when, err)
		}
		b, err := os.ReadFile(filepath.Join(root, xpc))
		if err != nil {
			t.Fatal(err)
		}
		var doc map[string]any
		if _, err := plist.Unmarshal(b, &doc); err != nil {
			t.Fatal(err)
		}
		jobs := doc["LaunchDaemons"].(map[string]any)
		if _, got := jobs["g"]; got != want {
			t.Errorf("%s: the job is there: %v, want %v", when, got, want)
		}
		for _, key := range []string{"a", "s"} {
			job, ok := jobs[key].(map[string]any)
			if ok != speech || ok && (job["MachServices"] == nil || job["RunAtLoad"] != nil || job["KeepAlive"] != nil) {
				t.Errorf("%s: speech job %s = %v", when, key, job)
			}
		}
		kbd, ok := jobs["k"].(map[string]any)
		if !ok {
			t.Errorf("%s: Standard keyboard job was pruned", when)
		} else {
			services, _ := kbd["MachServices"].(map[string]any)
			if services["com.apple.TextInput"] != true || services["com.apple.TextInput.preferences"] != true ||
				kbd["RunAtLoad"] != nil || kbd["KeepAlive"] != nil || kbd["LaunchEvents"] != nil {
				t.Errorf("%s: keyboard service was not retained on demand: %v", when, kbd)
			}
		}
		if jobs["b"] == nil || jobs["p"] != nil || jobs["d"] != nil {
			t.Errorf("%s: the other jobs: %v", when, jobs)
		}
	}
	check("no cache", true)
	check("no cache, again", true)
	speech = true
	check("keyboard services enabled", true)
	check("keyboard services warm", true)
	speech = false
	check("keyboard services disabled", true)
	write(gestaltCache, cache("24B156"))
	check("cached", false)
	write(gestaltCache, cache("24A1"))
	check("another iOS version's", true)
	write(gestaltCache, []byte("bplist00"))
	check("cut short", true)
	write(gestaltCache, cache("24B156"))
	check("cached again", false)
	if err := os.Remove(filepath.Join(root, gestaltCache)); err != nil {
		t.Fatal(err)
	}
	check("dropped", true)
}
