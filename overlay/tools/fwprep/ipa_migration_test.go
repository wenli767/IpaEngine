// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"bytes"
	"os"
	"path/filepath"
	"reflect"
	"testing"
)

func TestRetireUnifiedJobAndRestoreLegacy(t *testing.T) {
	root := t.TempDir()
	if err := os.MkdirAll(filepath.Join(root, "usr/libexec"), 0755); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"idroid-installd", "idroid-dns", "ipa-launch"} {
		if err := os.WriteFile(filepath.Join(root, "usr/libexec", name), []byte("fixture"), 0755); err != nil {
			t.Fatal(err)
		}
	}
	native := map[string]any{"Label": "com.apple.not-owned", "ProgramArguments": []any{"/bin/native"}}
	lds := map[string]any{
		unifiedJobKey: map[string]any{
			"Label":                "dev.idroid.daemon",
			"ProgramArguments":     []any{"/usr/libexec/idroid-daemon"},
			"EnvironmentVariables": map[string]any{"DYLD_INSERT_LIBRARIES": "/usr/libexec/ipa-register.dylib"},
		},
		"/System/Library/LaunchDaemons/com.apple.not-owned.plist": native,
		mdnsJobKey: map[string]any{"Label": "com.apple.mDNSResponder",
			"MachServices": map[string]any{"com.apple.dnssd.service": true}},
	}
	retired, err := retireUnifiedJob(lds)
	if err != nil || !retired {
		t.Fatalf("retire = %v, %v", retired, err)
	}
	if !ownJobs(root, lds) {
		t.Fatal("legacy jobs were not added")
	}
	if lds[unifiedJobKey] != nil {
		t.Fatal("v0.13 daemon still registered")
	}
	if !reflect.DeepEqual(lds[installerJobKey], installerJob()) {
		t.Fatal("installer job not restored")
	}
	if lds[dnsJobKey] == nil {
		t.Fatal("DNS service not restored")
	}
	if !reflect.DeepEqual(lds["/System/Library/LaunchDaemons/com.apple.not-owned.plist"], native) {
		t.Fatal("non-idroid job modified")
	}
	retired, err = retireUnifiedJob(lds)
	if err != nil || retired {
		t.Fatalf("second retirement = %v, %v", retired, err)
	}
	if ownJobs(root, lds) {
		t.Fatal("second migration changed jobs")
	}
}

func TestRetireUnifiedJobRejectsForeignOrMalformed(t *testing.T) {
	cases := []any{
		"not a job",
		map[string]any{"Label": "unexpected", "ProgramArguments": []any{"/usr/libexec/idroid-daemon"}},
		map[string]any{"Label": "dev.idroid.daemon", "ProgramArguments": []any{"/bin/foreign"}},
		map[string]any{"Label": "dev.idroid.daemon", "ProgramArguments": []any{"/usr/libexec/idroid-daemon", "unsafe"}},
		map[string]any{"Label": "dev.idroid.daemon", "Program": "/bin/foreign", "ProgramArguments": []any{"/usr/libexec/idroid-daemon"}},
	}
	for _, value := range cases {
		lds := map[string]any{unifiedJobKey: value}
		if changed, err := retireUnifiedJob(lds); changed || err == nil || lds[unifiedJobKey] == nil {
			t.Fatalf("unexpected removal of %v: %v, %v", value, changed, err)
		}
	}
}

func TestRejectUnknownUnifiedLiveJobBeforeRebuild(t *testing.T) {
	root := t.TempDir()
	xpc := filepath.Join(root, "System/Library/xpc")
	if err := os.MkdirAll(xpc, 0755); err != nil {
		t.Fatal(err)
	}
	cache := filepath.Join(xpc, "launchd.plist")
	native := map[string]any{"Label": "com.apple.test.native", "ProgramArguments": []any{"/usr/libexec/test"}}
	orig := map[string]any{"LaunchDaemons": map[string]any{"/System/Library/LaunchDaemons/com.apple.test.native.plist": native}}
	if err := writePlist(cache+".orig", orig); err != nil {
		t.Fatal(err)
	}
	live := map[string]any{"LaunchDaemons": map[string]any{unifiedJobKey: map[string]any{
		"Label": "unexpected", "ProgramArguments": []any{"/bin/foreign"},
	}}}
	if err := writePlist(cache, live); err != nil {
		t.Fatal(err)
	}
	before, err := os.ReadFile(cache)
	if err != nil {
		t.Fatal(err)
	}
	if err := pruneLaunchdCache(root); err == nil {
		t.Fatal("unknown job must block boot")
	}
	after, err := os.ReadFile(cache)
	if err != nil || !bytes.Equal(before, after) {
		t.Fatal("live job changed on failure")
	}
	if _, err := os.Stat(filepath.Join(xpc, ".launchd.own")); !os.IsNotExist(err) {
		t.Fatal("migration marker advanced on failure")
	}
}
