// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
    "strings"
    "testing"
)

func TestExperimentalSelectionFailClosed(t *testing.T) {
    t.Cleanup(func() { _ = selectExperimental("") })
    if err := selectExperimental("notifications,pluginkit"); err != nil { t.Fatal(err) }
    if !experimentalAllowed["com.apple.usernotificationsd"] ||
        !experimentalAllowed["com.apple.pluginkit.pkd"] { t.Fatal("selected services not applied") }
    if got := experimentalStamp(); got != "experimental-v1:notifications,pluginkit\n" {
        t.Fatalf("unexpected stamp %q", got)
    }
    for _, bad := range []string{"anything", "notifications,notifications", "notifications,,accounts"} {
        if err := selectExperimental(bad); err == nil { t.Errorf("%q accepted", bad) }
        if len(experimentalAllowed) != 0 || len(experimentalSelected) != 0 {
            t.Fatalf("%q did not clear all selections", bad)
        }
    }
}

func TestExperimentalBoardPruneReversible(t *testing.T) {
    t.Cleanup(func() { _ = selectExperimental("") })
    makeDoc := func() map[string]any {
        return map[string]any{"LaunchDaemons": map[string]any{
            "spring": map[string]any{"Label": "com.apple.SpringBoard"},
            "notif": map[string]any{"Label": "com.apple.usernotificationsd", "MachServices": map[string]any{"usernotifications": true}},
        }}
    }
    for _, tc := range []struct { selected string; want bool }{
        {"", false}, {"notifications", true}, {"", false},
    } {
        if err := selectExperimental(tc.selected); err != nil { t.Fatal(err) }
        doc := makeDoc()
        pruneLaunchdDocWith(doc, false, true)
        pruneAppMode(doc, true, false)
        _, exists := doc["LaunchDaemons"].(map[string]any)["notif"]
        if exists != tc.want { t.Errorf("selected %q: available=%v want %v", tc.selected, exists, tc.want) }
    }
    if strings.Contains(experimentalStamp(), "notifications") { t.Fatal("reset did not clear stamp") }
}
