// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestIPAUnifiedDaemonUpgrade(t *testing.T) {
	root := t.TempDir()
	for _, name := range []string{appModeFile, ipaBoardExe, "usr/libexec/idroid-daemon", "usr/libexec/ipa-register.dylib", "usr/libexec/ipa-launch"} {
		path := filepath.Join(root, name)
		if err := os.MkdirAll(filepath.Dir(path), 0755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte("-"), 0755); err != nil {
			t.Fatal(err)
		}
	}
	legacy := []string{installerJobKey, dnsJobKey, locationJobKey, cellularJobKey, appLaunchJobKey}
	services := map[string]any{"com.apple.dnssd.service": true}
	jobs := map[string]any{mdnsJobKey: map[string]any{"MachServices": services}}
	for _, key := range legacy {
		jobs[key] = map[string]any{}
	}
	if !ownJobs(root, jobs) || ownJobs(root, jobs) {
		t.Fatal("upgrade must converge after one boot")
	}
	for _, key := range legacy {
		if jobs[key] != nil {
			t.Fatal("duplicate job", key)
		}
	}
	daemon := jobs[daemonJobKey].(map[string]any)
	if daemon["ProgramArguments"].([]any)[0] != "/usr/libexec/idroid-daemon" ||
		daemon["EnvironmentVariables"].(map[string]any)["DYLD_INSERT_LIBRARIES"] != "/usr/libexec/ipa-register.dylib" {
		t.Fatal("registration helper missing from unified job")
	}
	if services["com.apple.dnssd.service"] != nil || daemon["MachServices"].(map[string]any)["com.apple.dnssd.service"] != true {
		t.Fatal("DNS ownership")
	}
}
