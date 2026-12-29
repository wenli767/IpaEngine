// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.ActivityManager;
import android.app.Notification;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.graphics.drawable.Icon;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;

/**
 * The running notification's Stop button: ends iOS, the GPU host, the lazy store and the
 * app's tasks, then the app's process. engine is the home screen's, which stays. Refused while iOS is downloaded or an IPA is installed.
 */
final class StopRuntime {
    static final String ACTION = "stop";
    private static boolean stopping;

    private StopRuntime() { }

    /** The notification's Stop button: sends ACTION to BackgroundService. */
    static Notification.Action action(Context c) {
        PendingIntent stop = PendingIntent.getService(c, 1,
                new Intent(c, BackgroundService.class).setAction(ACTION), PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Action.Builder(Icon.createWithResource(c, R.drawable.ic_launcher_monochrome),
                c.getString(R.string.running_stop), stop).build();
    }

    /**
     * The home screen's Stop: ends iOS, the GPU host and the lazy store, and leaves IpaEngine
     * open. `done` runs on the main thread. False, with nothing stopped, while iOS is
     * downloaded or an IPA is installed. On the main thread.
     */
    static synchronized boolean engine(Context c, Runnable done) {
        Context app = c.getApplicationContext();
        if (stopping || IosDownloadService.running() || Installer.busy()) {
            Toast.makeText(app, R.string.settings_device_busy, Toast.LENGTH_LONG).show();
            return false;
        }
        LocationLink.stop(app);
        new Thread(() -> {
            BackgroundService.stop();
            Kernel.restart(app);  // the next open starts it again
            LazyStore.stop();
            new Handler(Looper.getMainLooper()).post(() -> {
                MainActivity.finishVisible();
                done.run();
            });
        }, "stop-engine").start();
        return true;
    }

    /** Stops everything. On the main thread. */
    static synchronized void run(Context c) {
        if (stopping) return;
        Context app = c.getApplicationContext();
        if (DownloadService.running() || Installer.busy()) {
            Toast.makeText(app, R.string.settings_device_busy, Toast.LENGTH_LONG).show();
            return;
        }
        stopping = true;
        LocationLink.stop(app);
        new Thread(() -> {
            Kernel.shutdownAll(app);
            LazyStore.stop();
            new Handler(Looper.getMainLooper()).post(() -> {
                MainActivity.closeTask();
                for (ActivityManager.AppTask t : app.getSystemService(ActivityManager.class).getAppTasks())
                    t.finishAndRemoveTask();
                // Android may keep the process cached; end it once the tasks are gone.
                new Handler(Looper.getMainLooper()).postDelayed(
                        () -> android.os.Process.killProcess(android.os.Process.myPid()), 300);
            });
        }, "stop-runtime").start();
    }
}
