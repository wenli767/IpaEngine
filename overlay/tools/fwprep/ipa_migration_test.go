// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
    "os"
    "path/filepath"
    "reflect"
    "testing"
)

func TestRetireUnifiedJobAndRestoreLegacy(t *testing.T) {
    root := t.TempDir()
    if err := os.MkdirAll(filepath.Join(root, "usr/libexec"), 0755); err != nil { t.Fatal(err) }
    for _, name := range []string{"idroid-installd", "idroid-dns", "ipa-launch"} {
        if err := os.WriteFile(filepath.Join(root, "usr/libexec", name), []byte("fixture"), 0755); err != nil { t.Fatal(err) }
    }
    native := map[string]any{"Label": "com.apple.not-owned", "ProgramArguments": []any{"/bin/native"}}
    lds := map[string]any{
        unifiedJobKey: map[string]any{
            "Label": "dev.idroid.daemon",
            "ProgramArguments": []any{"/usr/libexec/idroid-daemon"},
            "EnvironmentVariables": map[string]any{"DYLD_INSERT_LIBRARIES": "/usr/libexec/ipa-register.dylib"},
        },
        "/System/Library/LaunchDaemons/com.apple.not-owned.plist": native,
        mdnsJobKey: map[string]any{"Label": "com.apple.mDNSResponder",
            "MachServices": map[string]any{"com.apple.dnssd.service": true}},
    }
    retired, err := retireUnifiedJob(lds)
    if err != nil || !retired { t.Fatalf("retire = %v, %v", retired, err) }
    if !ownJobs(root, lds) { t.Fatal("legacy jobs were not added") }
    if lds[unifiedJobKey] != nil { t.Fatal("v0.13 daemon still registered") }
    if !reflect.DeepEqual(lds[installerJobKey], installerJob()) { t.Fatal("installer job not restored") }
    if lds[dnsJobKey] == nil { t.Fatal("DNS service not restored") }
    if !reflect.DeepEqual(lds["/System/Library/LaunchDaemons/com.apple.not-owned.plist"], native) {
        t.Fatal("non-idroid job modified")
    }
    retired, err = retireUnifiedJob(lds)
    if err != nil || retired { t.Fatalf("second retirement = %v, %v", retired, err) }
    if ownJobs(root, lds) { t.Fatal("second migration changed jobs") }
}

func TestRetireUnifiedJobRejectsForeignOrMalformed(t *testing.T) {
    cases := []any{
        "not a job",
        map[string]any{"Label": "unexpected", "ProgramArguments": []any{"/usr/libexec/idroid-daemon"}},
        map[string]any{"Label": "dev.idroid.daemon", "ProgramArguments": []any{"/bin/foreign"}},
        map[string]any{"Label": "dev.idroid.daemon", "ProgramArguments": []any{"/usr/libexec/idroid-daemon", "unsafe"}},
    }
    for _, value := range cases {
        lds := map[string]any{unifiedJobKey: value}
        if changed, err := retireUnifiedJob(lds); changed || err == nil || lds[unifiedJobKey] == nil {
            t.Fatalf("unexpected removal of %v: %v, %v", value, changed, err)
        }
    }
}
