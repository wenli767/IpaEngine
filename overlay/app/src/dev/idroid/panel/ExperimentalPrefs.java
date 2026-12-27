// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.ArrayList;
import java.util.List;

/** A closed set of optional iOS jobs; never accept arbitrary launchd labels from UI. */
final class ExperimentalPrefs {
    static final String[] IDS = {"accounts", "network-helper", "notifications", "pluginkit", "system-events"};
    static final String[] LABELS = {"Accounts", "Network Helper", "Notifications", "PluginKit", "System Events"};
    private static final String PREFS = "ipa-experimental";
    private static final String LOGGING = "detailed-logging";
    private static final String PROGRAM = "target-program";

    private ExperimentalPrefs() { }

    static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    static boolean on(Context c, String id) {
        if (Arrays.binarySearch(IDS, id) < 0) return false;
        return prefs(c).getBoolean("service-" + id, false);
    }

    static void set(Context c, String id, boolean value) {
        if (Arrays.binarySearch(IDS, id) >= 0)
            prefs(c).edit().putBoolean("service-" + id, value).apply();
    }

    static String selected(Context c) {
        List<String> picked = new ArrayList<>();
        for (String id : IDS) if (on(c, id)) picked.add(id);
        return android.text.TextUtils.join(",", picked);
    }

    static boolean logging(Context c) {
        return prefs(c).getBoolean(LOGGING, false);
    }

    static void logging(Context c, boolean value) {
        prefs(c).edit().putBoolean(LOGGING, value).apply();
    }

    static String target(Context c) {
        String s = prefs(c).getString(PROGRAM, "AppProduction");
        return s != null && s.matches("[A-Za-z0-9_.-]{1,100}") ? s : "AppProduction";
    }

    static void target(Context c, String program) {
        if (program != null && program.matches("[A-Za-z0-9_.-]{1,100}"))
            prefs(c).edit().putString(PROGRAM, program).apply();
    }

    static void reset(Context c) {
        prefs(c).edit().clear().commit();
    }

    static String applied(Context c) {
        File report = new File(Kernel.home(c), "fwprep-experimental.txt");
        if (!report.isFile()) return "";
        try {
            return new String(Files.readAllBytes(report.toPath()), StandardCharsets.UTF_8);
        } catch (Exception ignored) {
            return "";
        }
    }

    static String registered(Context c, String id) {
        String report = applied(c);
        if (report.isEmpty()) return on(c, id) ? "Not yet checked" : "Off";
        String requested = entry(report, "requested");
        if (!requested.equals(selected(c))) return on(c, id) ? "On next restart" : "Off next restart";
        if (Arrays.asList(entry(report, "registered").split(",")).contains(id))
            return "Registered (not verified responsive)";
        if (Arrays.asList(entry(report, "unavailable").split(",")).contains(id))
            return "Unavailable in current iOS";
        return "Off";
    }

    private static String entry(String report, String key) {
        for (String line : report.split("\\n"))
            if (line.startsWith(key + "=")) return line.substring(key.length() + 1);
        return "";
    }
}
