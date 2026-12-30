// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.util.Log;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;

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

    static synchronized boolean start(Context c, File root) {
        File files = root.getParentFile();
        File sourceFile = new File(files, "store.source");
        if (!sourceFile.exists()) return true;
        File fwprep = new File(c.getApplicationInfo().nativeLibraryDir, "libfwprep.so");
        File sock = new File(files, "store.sock");
        try {
            if (running != null && running.isAlive()) {
                if (ready(sock)) return true;
                running.destroy();
                if (!running.waitFor(2, java.util.concurrent.TimeUnit.SECONDS)) return false;
            }
            String source = source(files);
            if (source.isEmpty()) throw new IOException("empty store.source");
            sock.delete();
            profile(c, files, "web.profile");
            profile(c, files, "keyboard.profile");
            profile(c, files, "symbols.profile");
            new File(files, "store.progress").delete();  // a stopped store's
            running = new ProcessBuilder(fwprep.getPath(), "store", "-root", root.getPath(), "-source", source)
                    .redirectErrorStream(true)
                    .redirectOutput(ProcessBuilder.Redirect.appendTo(new File(files, "store.log")))
                    .start();
            // ikernel probes once. A stale socket path or a live process alone is insufficient.
            for (int i = 0; i <= 50 && running.isAlive(); i++) {
                if (ready(sock)) return true;
                if (i < 50) Thread.sleep(100);
            }
            Log.w(TAG, "the lazy store did not start (files/store.log)");
        } catch (IOException e) {
            Log.w(TAG, "cannot start the lazy store", e);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        if (running != null) running.destroy();
        return false;
    }

    private static boolean ready(File sock) {
        if (!sock.exists()) return false;
        try (LocalSocket s = new LocalSocket()) {
            s.connect(new LocalSocketAddress(sock.getPath(), LocalSocketAddress.Namespace.FILESYSTEM));
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    /** Puts this APK's list of that name in the app's files, unless it is there. */
    private static void profile(Context c, File files, String name) {
        File file = new File(files, name);
        try (InputStream in = c.getAssets().open("ios/" + name)) {
            ByteArrayOutputStream list = new ByteArrayOutputStream();
            byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0; ) list.write(b, 0, n);
            if (file.exists() && Arrays.equals(Files.readAllBytes(file.toPath()), list.toByteArray())) return;
            Files.write(file.toPath(), list.toByteArray());
        } catch (IOException e) {
            Log.w(TAG, "no " + name, e);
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
