// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.os.Process;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/**
 * Ends the iOS helpers that have nothing to do, which keeps the app's child processes under
 * Android's limit (EngineUsage.PROCESS_LIMIT). launchd starts each one again when something
 * asks for it. A helper is idle when it has used no processor time for IDLE_LOOKS looks in a
 * row, or for FETCHING_LOOKS while the lazy store fetches files, which a helper may wait for.
 * Nothing ends while iOS installs an app or the store cannot reach its source.
 * BackgroundService runs it while iOS runs.
 */
final class IdleHelpers extends Thread {
    private static final long LOOK_MS = 10_000;
    private static final int IDLE_LOOKS = 2, FETCHING_LOOKS = 6;
    /** Programs launchd starts on demand, as the kernel cuts their names (15 characters). */
    private static final Set<String> HELPERS = new HashSet<>(Arrays.asList(
            "installd",
            "com.apple.Mobil",    // com.apple.MobileInstallationHelperService
            "iconservicesage",    // iconservicesagent
            "com.apple.datam",    // com.apple.datamigrator
            "ACCHWComponentA",    // ACCHWComponentAuthService
            "UserFontManager",
            "MobileGestaltHe",    // MobileGestaltHelper
            "PerfPowerTeleme"));  // PerfPowerTelemetryClientRegistrationService

    private static final class Seen {
        String name;
        long ticks;
        int idle;
    }

    private final Context context;
    private final InstallJobs jobs;
    private Map<Integer, Seen> seen = new HashMap<>();
    private long fetched = -1;

    IdleHelpers(Context c) {
        super("idle-helpers");
        context = c.getApplicationContext();
        jobs = new InstallJobs(Kernel.home(c));
        setDaemon(true);
    }

    /** Ends with interrupt(). */
    @Override
    public void run() {
        try {
            for (;;) {
                sleep(LOOK_MS);
                look();
            }
        } catch (InterruptedException e) {
            // iOS has ended
        }
    }

    private void look() {
        FetchProgress.State store = FetchProgress.read(context);
        long before = fetched;
        fetched = store == null ? -1 : store.fetched;
        if (Installer.busy() || jobs.guestBusy() || (store != null && (store.prefetching() || store.failing()))) {
            seen.clear();
            return;
        }
        int looks = fetched != before ? FETCHING_LOOKS : IDLE_LOOKS;
        Map<Integer, Seen> now = new HashMap<>();
        int uid = Process.myUid();
        String[] entries = new File("/proc").list();
        if (entries != null) for (String e : entries) {
            if (e.isEmpty() || e.charAt(0) < '0' || e.charAt(0) > '9') continue;
            String dir = "/proc/" + e;
            try {
                if (Os.stat(dir).st_uid != uid) continue;  // another app's
                Seen s = new Seen();
                s.name = EngineUsage.line(dir + "/comm");
                if (!HELPERS.contains(s.name) || !Os.readlink(dir + "/exe").contains("/libikernel.so")) continue;
                s.ticks = EngineUsage.ticks(dir);
                int pid = Integer.parseInt(e);
                Seen last = seen.get(pid);
                if (last != null && last.name.equals(s.name) && last.ticks == s.ticks) s.idle = last.idle + 1;
                if (s.idle >= looks) {
                    Os.kill(pid, OsConstants.SIGKILL);
                    Log.i("iDroid", "ended idle " + s.name);
                } else {
                    now.put(pid, s);
                }
            } catch (ErrnoException | IOException | RuntimeException x) {
                // it has ended
            }
        }
        seen = now;
    }
}
