// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.util.Log;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;

/**
 * The lazy store (fwprep store; docs/lazy-store.md in IpaEngine): fetches the parts of the
 * root iOS touches that are not on the phone yet. Started before iOS boots when
 * files/store.source names where the parts come from: "ipsw", Apple's server, or slim serve on
 * the PC, reached through adb reverse (http://127.0.0.1:47124). It listens on files/store.sock, logs its
 * fetches to files/store-fetch.log and writes its progress to files/store.progress
 * (FetchProgress shows it). files/web.profile, files/keyboard.profile and files/symbols.profile,
 * from the APK, list what web pages, the number keypad and an error's stack trace use: the store
 * fetches them when an app is on screen (WebParts), and web.profile also when a web view's process
 * first starts.
 */
final class LazyStore {
    private static final String TAG = "iDroid";
    private static Process running;

    private LazyStore() { }

    static boolean preload(Context c) {
        return c.getSharedPreferences("lazy_store", Context.MODE_PRIVATE).getBoolean("preload", false);
    }

    static void setPreload(Context c, boolean on) {
        c.getSharedPreferences("lazy_store", Context.MODE_PRIVATE).edit().putBoolean("preload", on).commit();
    }

    static synchronized void start(Context c, File root) {
        File files = root.getParentFile();
        File sourceFile = new File(files, "store.source");
        String boot = ExperimentState.boot(c);
        boolean preload = ExperimentState.preloadApplied(c);
        if (!sourceFile.exists()) {
            if (preload) ExperimentState.preloadOutcome(c, boot, "Not eligible: no lazy store");
            return;
        }
        if (running != null && running.isAlive()) {
            if (preload) ExperimentState.preloadOutcome(c, boot, "Not exercised: store already running");
            return;
        }
        File fwprep = new File(c.getApplicationInfo().nativeLibraryDir, "libfwprep.so");
        File sock = new File(files, "store.sock");
        try {
            String source = source(files);
            sock.delete();
            profile(c, files, "web.profile");
            profile(c, files, "keyboard.profile");
            profile(c, files, "symbols.profile");
            new File(files, "store.progress").delete();  // a stopped store's
            boolean logging = RuntimeLogging.enabled(c);
            ProcessBuilder builder = new ProcessBuilder(fwprep.getPath(), "store", "-root", root.getPath(), "-source", source)
                    .redirectErrorStream(true)
                    .redirectOutput(logging ? ProcessBuilder.Redirect.appendTo(new File(files, "store.log"))
                            : ProcessBuilder.Redirect.to(RuntimeLogging.DISCARD));
            if (!logging) builder.environment().put(RuntimeLogging.QUIET_ENV, "1");
            running = builder.start();
            // ikernel looks for the socket when it maps the cache.
            for (int i = 0; i < 50 && !sock.exists() && running.isAlive(); i++) Thread.sleep(100);
            if (!sock.exists()) {
                Log.w(TAG, "the lazy store did not start (files/store.log)");
                if (preload) ExperimentState.preloadOutcome(c, boot, "Failed: store not available");
            } else if (preload && (!source.equals("ipsw") || Device.current(c) != Device.PHONE)) {
                ExperimentState.preloadOutcome(c, boot, "Not eligible: requires Apple lazy store on iPhone");
            } else if (preload) {
                Context app = c.getApplicationContext();
                new Thread(() -> {
                    try {
                        if (files.getUsableSpace() < (256L << 20)) {
                            ExperimentState.preloadOutcome(app, boot, "Not eligible: low storage");
                            return;
                        }
                        android.net.ConnectivityManager cm = app.getSystemService(android.net.ConnectivityManager.class);
                        if (cm == null || cm.getActiveNetwork() == null || cm.isActiveNetworkMetered()) {
                            ExperimentState.preloadOutcome(app, boot, "Not eligible: no unmetered network");
                            return;
                        }
                        if (!profile(app, files, "interaction.profile")) {
                            ExperimentState.preloadOutcome(app, boot, "Failed: preload profile unavailable");
                            return;
                        }
                        if (!ExperimentState.isCurrent(app, boot)) return;
                        ExperimentState.preloadOutcome(app, boot, "Attempted");
                        boolean accepted = WebParts.ask(sock, "interaction");
                        ExperimentState.preloadOutcome(app, boot, accepted
                            ? "Activated: preload request accepted (completion not measured)"
                            : "Failed: preload request rejected");
                    } catch (IOException | SecurityException e) {
                        ExperimentState.preloadOutcome(app, boot, "Failed: preload request unavailable");
                        Log.w(TAG, "Cannot request optional iOS preload", e);
                    }
                }, "ios-preload").start();
            }
        } catch (IOException e) {
            Log.w(TAG, "cannot start the lazy store", e);
            if (preload) ExperimentState.preloadOutcome(c, boot, "Failed: store launch");
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            if (preload) ExperimentState.preloadOutcome(c, boot, "Failed: store launch interrupted");
        }
    }

    /** Puts this APK's list of that name in the app's files, unless it is there. */
    private static boolean profile(Context c, File files, String name) {
        File file = new File(files, name);
        try (InputStream in = c.getAssets().open("ios/" + name)) {
            ByteArrayOutputStream list = new ByteArrayOutputStream();
            byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0; ) list.write(b, 0, n);
            if (file.exists() && Arrays.equals(Files.readAllBytes(file.toPath()), list.toByteArray())) return true;
            Files.write(file.toPath(), list.toByteArray());
            return true;
        } catch (IOException e) {
            Log.w(TAG, "no " + name, e);
            return false;
        }
    }

    private static String source(File files) throws IOException {
        return new String(Files.readAllBytes(new File(files, "store.source").toPath()), StandardCharsets.UTF_8).trim();
    }

    /** What to tell the user when parts cannot be fetched. */
    static String unreachable(Context c) {
        return unreachable(c, R.string.fetch_error_apple);
    }

    /** The same while iOS runs: the parts it has work, others are still to come. */
    static String missing(Context c) {
        return unreachable(c, R.string.fetch_missing);
    }

    private static String unreachable(Context c, int fromApple) {
        boolean apple = false;
        try {
            apple = source(Kernel.home(c)).startsWith("ipsw");
        } catch (IOException ignored) { }
        return c.getString(apple ? fromApple : R.string.fetch_error);
    }

    /** Ends the store's process, if it runs. */
    static synchronized void stop() {
        if (running != null) running.destroy();
        running = null;
    }
}
