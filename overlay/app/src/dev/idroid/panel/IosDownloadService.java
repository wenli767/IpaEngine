// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;

/**
 * Installs iOS from Apple's server: fwprep net-install (docs/lazy-store.md in IpaEngine) makes
 * the root from the index in the APK and downloads what the first start needs. It runs in the
 * foreground with a notification. Stopped, it goes on from there the next time.
 * IpaSetupActivity starts it and shows its status.
 */
public final class IosDownloadService extends Service {
    /** What the first start downloads, about (docs/lazy-store.md). */
    static final long SIZE = 1_500_000_000L;
    /** What the root needs on the phone, about. */
    static final long SPACE = 3_000_000_000L;

    private static final String TAG = "iDroid";
    private static final String START = "dev.idroid.panel.ios.START", STOP = "dev.idroid.panel.ios.STOP";
    private static final String CHANNEL = "download";
    private static final int NOTIFICATION = 4;
    private static final String INDEX = "ios/index.gz", PROFILE = "ios/app.profile";

    private static volatile boolean running, stopped;
    private static volatile Process process;
    private static volatile String step = "", error;
    private static volatile long done, total;
    private static volatile long since, doneBefore = -1;  // this run's first progress: its time, and what earlier runs did

    private final Handler main = new Handler(Looper.getMainLooper());
    private PowerManager.WakeLock wake;
    private WifiManager.WifiLock wifi;

    // Called by the setup screen, which is in front: a plain start is allowed.
    static void start(Context c) {
        c.startService(new Intent(c, IosDownloadService.class).setAction(START));
    }

    static void stop(Context c) {
        c.startService(new Intent(c, IosDownloadService.class).setAction(STOP));
    }

    static boolean running() {
        return running;
    }

    /** Why the last run failed, or null. */
    static String error() {
        return error;
    }

    /** Whether this APK has the index and the profile. */
    static boolean available(Context c) {
        try {
            String[] have = c.getAssets().list("ios");
            return have != null && Arrays.asList(have).containsAll(Arrays.asList("index.gz", "app.profile"));
        } catch (IOException e) {
            return false;
        }
    }

    /** Whether an earlier run left something to go on from. */
    static boolean started(Context c) {
        return new File(Kernel.home(c), "root.new").exists();
    }

    /** The download's progress in thousandths, or -1 in the steps before it. */
    static int permille() {
        return "download".equals(step) && total > 0 ? (int) Math.min(1000, done * 1000 / total) : -1;
    }

    /** One line on what is going on. */
    static String line(Context c) {
        int p = permille();
        if (p < 0) return c.getString(R.string.setup_ios_preparing);
        String s = c.getString(R.string.fetch_progress, p / 10, mb(done), mb(total));
        double elapsed = (System.nanoTime() - since) / 1e9;
        long got = done - doneBefore;
        if (elapsed < 10 || got * 100 < total - doneBefore) return s;
        return s + "\n" + c.getString(R.string.time_left, Setup.duration(c, (long) (elapsed * (total - done) / got)));
    }

    private static String mb(long n) {
        return String.valueOf(n / 1_000_000);
    }

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(AppLanguage.wrap(base));
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || STOP.equals(intent.getAction())) {
            end();
            if (!running) stopSelf();
            return START_NOT_STICKY;
        }
        if (running) return START_NOT_STICKY;
        running = true;
        stopped = false;
        error = null;
        step = "";
        done = total = 0;
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q)
                startForeground(NOTIFICATION, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            else
                startForeground(NOTIFICATION, notification());
        } catch (RuntimeException e) {
            Log.w(TAG, "iOS download: not let into the foreground", e);
        }
        wake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "IpaEngine:ios");
        wake.acquire();
        wifi = getSystemService(WifiManager.class).createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "IpaEngine:ios");
        wifi.acquire();
        new Thread(() -> {
            try {
                install();
            } catch (IOException | RuntimeException e) {
                Log.w(TAG, "iOS download failed (files/fwprep.log)", e);
                if (!stopped) error = String.valueOf(e.getMessage());
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            } finally {
                main.post(this::finished);
            }
        }, "ios download").start();
        main.postDelayed(update, 1000);
        return START_NOT_STICKY;
    }

    // Android 15 and later limit how long a dataSync service runs in the background.
    @Override
    public void onTimeout(int startId, int fgsType) {
        end();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    private static void end() {
        stopped = true;
        Process p = process;
        if (p != null) p.destroyForcibly();
    }

    private void finished() {
        main.removeCallbacks(update);
        running = false;
        if (wake.isHeld()) wake.release();
        if (wifi.isHeld()) wifi.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        getSystemService(NotificationManager.class).cancel(NOTIFICATION);
        stopSelf();
    }

    private void install() throws IOException, InterruptedException {
        if (Kernel.hasFirmware(this)) return;
        File home = Kernel.home(this), index = new File(home, "ios.index.gz");
        File bundled = unpack(INDEX, new File(home, "ios.index.gz.new"));
        // An unfinished root of another index is of no use.
        if (!index.exists() || !Arrays.equals(Files.readAllBytes(bundled.toPath()), Files.readAllBytes(index.toPath())))
            FirmwareInstall.deleteTree(new File(home, "root.new"));
        rename(bundled, index);
        new File(home, "store.prefetch.done").delete();
        rename(unpack(PROFILE, new File(home, "store.prefetch.new")), new File(home, "store.prefetch"));
        Files.write(new File(home, "store.source").toPath(), "ipsw\n".getBytes(StandardCharsets.UTF_8));

        LazyStore.stop();  // it would hold store.sock
        String libs = getApplicationInfo().nativeLibraryDir, failure = null;
        ProcessBuilder builder = new ProcessBuilder(libs + "/libfwprep.so", "net-install",
                "-root", new File(home, "root").getPath(), "-ikernel", libs + "/libikernel.so")
                .directory(home)
                .redirectError(RuntimeLogging.output(this, new File(home, "fwprep.log")));
        if (!RuntimeLogging.enabled(this)) builder.environment().put(RuntimeLogging.QUIET_ENV, "1");
        Process p = builder.start();
        process = p;
        if (stopped) p.destroyForcibly();
        boolean complete = false;
        try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream(), StandardCharsets.UTF_8))) {
            for (String line; (line = r.readLine()) != null; ) {
                String[] w = line.split(" ", 3);
                if (w[0].equals("step") && w.length == 2) {
                    done = total = 0;
                    doneBefore = -1;
                    step = w[1];
                    complete = w[1].equals("done");
                } else if (w[0].equals("progress") && w.length == 3) {
                    long now = Long.parseLong(w[1]);
                    if (doneBefore < 0) {
                        since = System.nanoTime();
                        doneBefore = now;
                    }
                    done = now;
                    total = Long.parseLong(w[2]);
                } else if (w[0].equals("error")) {
                    failure = line.substring(5).trim();
                }
            }
        } catch (IOException e) {
            if (!stopped) throw e;
        } finally {
            if (p.isAlive() && !complete) p.destroyForcibly();
        }
        int exit = p.waitFor();
        process = null;
        if (!stopped && (exit != 0 || !complete))
            throw new IOException(failure != null ? failure : "fwprep exited with " + exit);
    }

    private File unpack(String asset, File to) throws IOException {
        try (InputStream in = getAssets().open(asset)) {
            Files.copy(in, to.toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
        return to;
    }

    private static void rename(File from, File to) throws IOException {
        Files.move(from.toPath(), to.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    private final Runnable update = new Runnable() {
        @Override
        public void run() {
            if (!running) return;
            getSystemService(NotificationManager.class).notify(NOTIFICATION, notification());
            main.postDelayed(this, 1000);
        }
    };

    private Notification notification() {
        getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel(CHANNEL,
                getString(R.string.notification_channel), NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, IpaSetupActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE);
        PendingIntent stop = PendingIntent.getService(this, 1,
                new Intent(this, IosDownloadService.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        int p = permille();
        return new Notification.Builder(this, CHANNEL)
                .setSmallIcon(R.drawable.ic_launcher_monochrome)
                .setContentTitle(getString(R.string.setup_ios_downloading))
                .setContentText(line(this).replace("\n", " · "))
                .setProgress(1000, Math.max(p, 0), p < 0)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setContentIntent(open)
                .addAction(new Notification.Action.Builder(
                        Icon.createWithResource(this, R.drawable.ic_launcher_monochrome),
                        getString(R.string.setup_ios_pause), stop).build())
                .build();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
