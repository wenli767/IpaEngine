// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
    "fmt"
    "os"
    "path/filepath"
    "sort"
    "strings"

    "github.com/blacktop/go-plist"
)

// Experimental options are deliberately closed to exactly these launchd job labels.
var experimentalLabels = map[string]string{
    "accounts": "com.apple.accountsd",
    "network-helper": "com.apple.nehelper",
    "notifications": "com.apple.usernotificationsd",
    "pluginkit": "com.apple.pluginkit.pkd",
    "system-events": "com.apple.UserEventAgent-System",
}

// This is scoped to one fwprep process (jobCmd sets it before every prune).
var experimentalAllowed = map[string]bool{}
var experimentalSelected = []string{}

func selectExperimental(raw string) error {
    experimentalAllowed = map[string]bool{}
    experimentalSelected = nil
    if raw == "" {
        return nil
    }
    choices := strings.Split(raw, ",")
    seen := map[string]bool{}
    for _, id := range choices {
        label, ok := experimentalLabels[id]
        if !ok || seen[id] {
            experimentalAllowed = map[string]bool{}
            experimentalSelected = nil
            return fmt.Errorf("invalid experimental service %q: using lightweight defaults", id)
        }
        seen[id] = true
        experimentalAllowed[label] = true
        experimentalSelected = append(experimentalSelected, id)
    }
    sort.Strings(experimentalSelected)
    return nil
}

func experimentalStamp() string {
    if len(experimentalSelected) == 0 {
        return "" // exact upstream stamp and behavior with no experimental options
    }
    return "experimental-v1:" + strings.Join(experimentalSelected, ",") + "\n"
}

// disableDaemonsBut leaves earlier disabled.plist entries alone. A selected
// experimental daemon must not inherit a stale true flag from an earlier boot.
func enableExperimentalDisabledEntries(root string) error {
    if len(experimentalAllowed) == 0 {
        return nil
    }
    path := filepath.Join(root, "private/var/db/com.apple.xpc.launchd/disabled.plist")
    b, err := os.ReadFile(path)
    if os.IsNotExist(err) {
        return nil
    }
    if err != nil {
        return err
    }
    var dict map[string]any
    if _, err := plist.Unmarshal(b, &dict); err != nil {
        return err
    }
    if dict == nil {
        return nil
    }
    changed := false
    for label := range experimentalAllowed {
        if _, ok := dict[label]; ok {
            delete(dict, label)
            changed = true
        }
    }
    if !changed {
        return nil
    }
    out, err := plist.MarshalIndent(dict, plist.XMLFormat, "\t")
    if err != nil {
        return err
    }
    return writeFileAtomic(path, out)
}

// This is a registration report, not a claim that a Mach service responds.
// It is regenerated on each boot and read by Android Settings.
func writeExperimentalReport(root string) error {
    registered := []string{}
    unavailable := []string{}
    jobs, _ := binaryLaunchdJobs(filepath.Join(root, "System/Library/xpc/launchd.plist"))
    present := map[string]bool{}
    for _, raw := range jobs {
        if job, ok := raw.(map[string]any); ok {
            if label, ok := job["Label"].(string); ok {
                present[label] = true
            }
        }
    }
    for _, id := range experimentalSelected {
        if present[experimentalLabels[id]] {
            registered = append(registered, id)
        } else {
            unavailable = append(unavailable, id)
        }
    }
    data := "requested=" + strings.Join(experimentalSelected, ",") + "\n" +
        "registered=" + strings.Join(registered, ",") + "\n" +
        "unavailable=" + strings.Join(unavailable, ",") + "\n" +
        "note=registered does not guarantee responsive\n"
    return writeFileAtomic(filepath.Join(filepath.Dir(root), "fwprep-experimental.txt"), []byte(data))
}
