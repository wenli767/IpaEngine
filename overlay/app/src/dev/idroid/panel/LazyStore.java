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
 * (FetchProgress shows it). files/web.profile, from the APK, lists what web pages use: the store
 * fetches it when a web view's process first starts.
 */
final class LazyStore {
    private static final String TAG = "iDroid";
    private static Process running;

    private LazyStore() { }

    static synchronized void start(Context c, File root) {
        File files = root.getParentFile();
        File sourceFile = new File(files, "store.source");
        if (!sourceFile.exists()) return;
        if (running != null && running.isAlive()) return;
        File fwprep = new File(c.getApplicationInfo().nativeLibraryDir, "libfwprep.so");
        File sock = new File(files, "store.sock");
        try {
            String source = source(files);
            sock.delete();
            webProfile(c, new File(files, "web.profile"));
            new File(files, "store.progress").delete();  // a stopped store's
            running = new ProcessBuilder(fwprep.getPath(), "store", "-root", root.getPath(), "-source", source)
                    .redirectErrorStream(true)
                    .redirectOutput(ProcessBuilder.Redirect.appendTo(new File(files, "store.log")))
                    .start();
            // ikernel looks for the socket when it maps the cache.
            for (int i = 0; i < 50 && !sock.exists() && running.isAlive(); i++) Thread.sleep(100);
            if (!sock.exists()) Log.w(TAG, "the lazy store did not start (files/store.log)");
        } catch (IOException e) {
            Log.w(TAG, "cannot start the lazy store", e);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    /** Puts this APK's list in the file, unless it is there. */
    private static void webProfile(Context c, File file) {
        try (InputStream in = c.getAssets().open("ios/web.profile")) {
            ByteArrayOutputStream list = new ByteArrayOutputStream();
            byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0; ) list.write(b, 0, n);
            if (file.exists() && Arrays.equals(Files.readAllBytes(file.toPath()), list.toByteArray())) return;
            Files.write(file.toPath(), list.toByteArray());
        } catch (IOException e) {
            Log.w(TAG, "no list for web pages", e);
        }
    }

    private static String source(File files) throws IOException {
        return new String(Files.readAllBytes(new File(files, "store.source").toPath()), StandardCharsets.UTF_8).trim();
    }

    /** What to tell the user when parts cannot be fetched. */
    static String unreachable(Context c) {
        boolean apple = false;
        try {
            apple = source(Kernel.home(c)).startsWith("ipsw");
        } catch (IOException ignored) { }
        return c.getString(apple ? R.string.fetch_error_apple : R.string.fetch_error);
    }

    /** Ends the store's process, if it runs. */
    static synchronized void stop() {
        if (running != null) running.destroy();
        running = null;
    }
}
