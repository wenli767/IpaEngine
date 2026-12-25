// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/**
 * The parts of iOS that web pages use (files/web.profile): once an app that links WebKit is on
 * screen, the lazy store fetches the missing ones, after what the app asks for itself. On a
 * metered network they wait for the first web view (ikernel asks for them then).
 */
final class WebParts {
    private static final String TAG = "iDroid";
    /** Load commands are smaller than this. */
    private static final int MAX_COMMANDS = 4 << 20;

    private WebParts() { }

    /** App mode's app came on screen. Returns at once. */
    static void appShown(Context context) {
        Context c = context.getApplicationContext();
        new Thread(() -> {
            String id = IpaApps.current(c);
            IpaApps.App app = id.isEmpty() || id.equals(IpaApps.NONE) ? null : IpaApps.find(c, id);
            if (app == null || !usedBy(app.bundle, app.program)) return;
            if (c.getSystemService(ConnectivityManager.class).isActiveNetworkMetered()) return;
            try {
                ask(new File(Kernel.home(c), "store.sock"));
            } catch (IOException e) {
                Log.w(TAG, "cannot ask for the web parts", e);
            }
        }, "web-parts").start();
    }

    private static void ask(File store) throws IOException {
        try (LocalSocket s = new LocalSocket()) {
            s.connect(new LocalSocketAddress(store.getPath(), LocalSocketAddress.Namespace.FILESYSTEM));
            s.setSoTimeout(5000);
            s.getOutputStream().write("soon web\n".getBytes(StandardCharsets.US_ASCII));
            byte[] b = new byte[32];
            int n = s.getInputStream().read(b);
            if (n < 2 || b[0] != 'o') Log.w(TAG, "the store does not fetch the web parts");
        }
    }

    /** Whether the bundle's program, or a library in its Frameworks, links WebKit. */
    static boolean usedBy(File bundle, String program) {
        if (program != null && linksWebKit(new File(bundle, program))) return true;
        File[] libraries = new File(bundle, "Frameworks").listFiles();
        if (libraries == null) return false;
        for (File f : libraries) {
            String name = f.getName();
            if (linksWebKit(name.endsWith(".framework") ? new File(f, name.substring(0, name.length() - 10)) : f))
                return true;
        }
        return false;
    }

    /** Whether the Mach-O file's load commands name WebKit (or WebKit's SwiftUI library). */
    private static boolean linksWebKit(File file) {
        if (!file.isFile()) return false;
        try (RandomAccessFile f = new RandomAccessFile(file, "r")) {
            long at = 0;
            int magic = f.readInt();
            if (magic == 0xcafebabe) {  // a file for several processors: arm64's
                int count = Math.min(f.readInt(), 16);
                at = -1;
                for (int i = 0; i < count && at < 0; i++) {
                    f.seek(8 + 20L * i);
                    if (f.readInt() != 0x0100000c) continue;
                    f.readInt();
                    at = f.readInt() & 0xffffffffL;
                }
                if (at < 0) return false;
                f.seek(at);
                magic = f.readInt();
            }
            if (magic != 0xcffaedfe) return false;
            f.seek(at + 20);
            byte[] commands = new byte[Math.min(Math.max(Integer.reverseBytes(f.readInt()), 0), MAX_COMMANDS)];
            f.seek(at + 32);
            f.readFully(commands);
            String s = new String(commands, StandardCharsets.ISO_8859_1);
            return s.contains("/WebKit.framework/") || s.contains("/_WebKit_SwiftUI.framework/");
        } catch (IOException e) {
            return false;
        }
    }
}
