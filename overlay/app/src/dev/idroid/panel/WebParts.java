// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/**
 * The parts of iOS that the lazy store fetches once an app is on screen, after what the app asks
 * for itself: the number keypad's (files/keyboard.profile), those an app reads when it makes a
 * stack trace, such as for a failed connection (files/symbols.profile), then, if the app links
 * WebKit, those of web pages (files/web.profile). On a metered network none is fetched ahead: web
 * pages' come with the first web view (ikernel asks for them then), the others with their first use.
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
            if (app == null) return;
            if (c.getSystemService(ConnectivityManager.class).isActiveNetworkMetered()) return;
            File store = new File(Kernel.home(c), "store.sock");
            try {
                ask(store, "keyboard");
                ask(store, "symbols");
                if (usedBy(app.bundle, app.program)) ask(store, "web");
            } catch (IOException e) {
                Log.w(TAG, "cannot ask for parts of iOS", e);
            }
        }, "web-parts").start();
    }

    static boolean ask(File store, String profile) throws IOException {
        try (LocalSocket s = new LocalSocket()) {
            s.connect(new LocalSocketAddress(store.getPath(), LocalSocketAddress.Namespace.FILESYSTEM));
            s.setSoTimeout(5000);
            s.getOutputStream().write(("soon " + profile + "\n").getBytes(StandardCharsets.US_ASCII));
            InputStream reply = s.getInputStream();
            if (reply.read() != 'o' || reply.read() != 'k' || reply.read() != '\n') {
                Log.w(TAG, "the store does not fetch " + profile);
                return false;
            }
            return true;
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
