// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.content.pm.ActivityInfo;
import android.os.Handler;
import android.os.Looper;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.function.IntConsumer;

/**
 * Turns the window with the iOS app in app mode. ipa-board writes the orientations the app can be
 * shown in now to /private/var/idroid/app-turns: a number with the bit 1 << n for each of
 * UIInterfaceOrientation's (1 portrait, 2 upside down, 3 and 4 landscape). The window takes one of
 * them, and a byte '1' to '4' in the FIFO app-open tells ipa-board how the phone is held then.
 * Main thread.
 */
final class AppTurn {
    private static final long LOOK_MS = 300;
    private static final int PORTRAIT = 1 << 1, LANDSCAPE = 1 << 3, REVERSE = 1 << 4;

    private final File file, fifo;
    private final PanelView panel;
    private final IntConsumer window;
    private final Handler main = new Handler(Looper.getMainLooper());
    private long read;  // the time of the file that was read last
    private int turns, told;  // 0: none

    /** `window` is given the orientation the activity is to request (ActivityInfo). */
    AppTurn(Context c, PanelView p, IntConsumer window) {
        file = file(c);
        fifo = new File(file.getParentFile(), "app-open");
        panel = p;
        this.window = window;
    }

    private static File file(Context c) {
        return new File(Kernel.home(c), "root/private/var/idroid/app-turns");
    }

    /** Another app is about to open, or iOS is about to boot: what the last app said goes. */
    static void forget(Context c) {
        file(c).delete();
    }

    /** Follows the app until stop. */
    void start() {
        stop();
        main.post(look);
    }

    void stop() {
        main.removeCallbacks(look);
    }

    private final Runnable look = new Runnable() {
        @Override
        public void run() {
            update();
            main.postDelayed(this, LOOK_MS);
        }
    };

    /** Turns the window if the app has changed what it can be shown in, and tells ipa-board if the phone has turned. */
    void update() {
        long time = file.lastModified();  // 0: there is none
        if (time != read) {
            int now = time == 0 ? 0 : read();
            if (time != 0 && now == 0) return;  // being written
            read = time;
            turns = now;
            told = 0;
            window.accept(requested(turns));
        }
        int held = panel.orientation();
        if (turns != 0 && held != told && Installer.listening(fifo) && Installer.signal(fifo, (byte) ('0' + held)))
            told = held;
    }

    private int read() {
        try {
            return Integer.parseInt(new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8).trim());
        } catch (IOException | NumberFormatException e) {
            return 0;
        }
    }

    /** What the window requests for `turns`. Only an app for both turns with the phone, unless Android's rotation is locked. */
    static int requested(int turns) {
        if ((turns & (LANDSCAPE | REVERSE)) == 0) return ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
        if ((turns & PORTRAIT) != 0) return ActivityInfo.SCREEN_ORIENTATION_USER;
        if ((turns & REVERSE) == 0) return ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE;
        if ((turns & LANDSCAPE) == 0) return ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE;
        return ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE;
    }
}
