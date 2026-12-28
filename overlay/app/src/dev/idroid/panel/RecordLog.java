// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * "Record logs" in an app's menu (HomeActivity): while it is on, each start of iOS has ikernel
 * write what that app's programs, its own and its extensions', ask of iOS, and what they print, to
 * ikernel.log. It stays on until the user stops it; docs/logging.md.
 */
final class RecordLog {
    private static final String PREFS = "record", APP = "app", NAME = "name", PROGRAMS = "programs";
    /** The most that ikernel's --only takes, in bytes. */
    private static final int MAX_PROGRAMS = 255;

    private RecordLog() { }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    /** The bundle ID of the app that is recorded, or null. */
    static String app(Context c) {
        return prefs(c).getString(APP, null);
    }

    /** The name of the app that is recorded, or null. */
    static String name(Context c) {
        return prefs(c).getString(NAME, null);
    }

    /** Records `app` from iOS's next start on. False if it has no program to record. Not on the main thread. */
    static boolean set(Context c, IpaApps.App app) {
        String programs = programs(app.program, app.bundle);
        return !programs.isEmpty() && prefs(c).edit().putString(APP, app.id).putString(NAME, app.name)
                .putString(PROGRAMS, programs).commit();
    }

    /** Ends the recording and deletes its logs. For when iOS is off. */
    static void clear(Context c) {
        prefs(c).edit().clear().commit();
        for (String log : new String[] {"ikernel.log", "ikernel.previous.log"}) new File(Kernel.home(c), log).delete();
    }

    /** The names of an app's program and of its extensions', as --only takes them: with commas between. */
    static String programs(String program, File bundle) {
        List<String> names = new ArrayList<>();
        if (program != null) names.add(program);
        for (String folder : new String[] {"PlugIns", "Extensions"}) {
            File[] extensions = new File(bundle, folder).listFiles((dir, name) -> name.endsWith(".appex"));
            if (extensions == null) continue;
            Arrays.sort(extensions);
            for (File extension : extensions) {
                File binary = IpaPayload.executable(extension);
                if (binary != null) names.add(binary.getName());
            }
        }
        StringBuilder all = new StringBuilder();
        int bytes = 0;
        for (String name : names) {
            int more = name.getBytes(java.nio.charset.StandardCharsets.UTF_8).length + (all.length() == 0 ? 0 : 1);
            if (name.isEmpty() || name.indexOf(',') >= 0 || bytes + more > MAX_PROGRAMS) continue;
            all.append(all.length() == 0 ? "" : ",").append(name);
            bytes += more;
        }
        return all.toString();
    }

    /** ikernel's options for the recording, or none. */
    static List<String> options(Context c) {
        if (!RuntimeLogging.enabled(c)) return java.util.Collections.emptyList();
        String programs = prefs(c).getString(PROGRAMS, null);
        return programs == null ? Collections.emptyList() : Arrays.asList(
                "--log", "trap,path",                       // each request to iOS, and the files looked for
                "--only", programs,
                "--guest-env", "OS_ACTIVITY_DT_MODE=1");    // iOS's log messages on the standard error output
    }
}
