// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Map;

/**
 * Asks what iOS asks: whether an app may use the camera, the photos or the location, and its
 * other alerts. ipa-board writes each as /private/var/idroid/ask-N, a property list of the
 * alert's texts. The button goes into answer-N, and a byte into the FIFO app-open says so. An
 * alert stays until it is answered or iOS takes it back. Back presses the button of an alert with
 * only one; from any other it leaves the app, and the alert is there again when the app is.
 * Main thread.
 */
final class AskDialog {
    private static final int SLOTS = 8;  // guest/board/ipa-board.c's kAsks
    private static final long LOOK_MS = 300;

    private final Activity activity;
    private final Runnable leave;
    private final File dir;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final AlertDialog[] dialogs = new AlertDialog[SLOTS];
    private final long[] shown = new long[SLOTS];  // the time of the file each shows

    /** `leave` leaves the iOS app for IpaEngine's home. */
    AskDialog(Activity a, Runnable leave) {
        activity = a;
        this.leave = leave;
        dir = dir(a);
    }

    private static File dir(Context c) {
        return new File(Kernel.home(c), "root/private/var/idroid");
    }

    /** iOS is about to boot: what the last one asked goes. */
    static void forget(Context c) {
        for (int i = 0; i < SLOTS; i++) {
            new File(dir(c), "ask-" + i).delete();
            new File(dir(c), "answer-" + i).delete();
        }
    }

    /** Shows the alerts there are, and those that come, until stop. */
    void start() {
        stop();
        main.post(look);
    }

    /** Takes the alerts off the screen; they are not answered. */
    void stop() {
        main.removeCallbacks(look);
        for (int i = 0; i < SLOTS; i++) dismiss(i);
    }

    private final Runnable look = new Runnable() {
        @Override
        public void run() {
            for (int i = 0; i < SLOTS; i++) {
                long time = new File(dir, "ask-" + i).lastModified();  // 0: there is none
                if (time == shown[i]) continue;
                dismiss(i);
                if (time != 0) show(i, time);
            }
            main.postDelayed(this, LOOK_MS);
        }
    };

    private void dismiss(int i) {
        if (dialogs[i] != null) dialogs[i].dismiss();
        dialogs[i] = null;
        shown[i] = 0;
    }

    private void show(int i, long time) {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        Map<String, String> alert;
        try {
            alert = IpaPayload.read(Files.readAllBytes(new File(dir, "ask-" + i).toPath()));
        } catch (IOException e) {
            return;  // taken back just now
        }
        shown[i] = time;
        if (alert == null) {
            answer(i, 3);
            return;
        }
        AlertDialog.Builder b = new AlertDialog.Builder(activity)
                .setTitle(alert.get("AlertHeader"))
                .setMessage(alert.get("AlertMessage"));
        String yes = alert.get("DefaultButtonTitle"), no = alert.get("AlternateButtonTitle");
        String other = alert.get("OtherButtonTitle");
        // iOS's permission questions have no default button: Allow is the other one.
        if (yes == null && other == null && no == null) yes = activity.getString(android.R.string.ok);
        if (yes != null) b.setPositiveButton(yes, (d, w) -> answer(i, 0));
        if (no != null) b.setNegativeButton(no, (d, w) -> answer(i, 1));
        if (other != null && yes != null) b.setNeutralButton(other, (d, w) -> answer(i, 2));
        else if (other != null) b.setPositiveButton(other, (d, w) -> answer(i, 2));
        int only = yes != null && no == null && other == null ? 0
                : no != null && yes == null && other == null ? 1
                : other != null && yes == null && no == null ? 2 : -1;
        b.setOnCancelListener(d -> {  // Back
            if (only >= 0) {
                answer(i, only);
                return;
            }
            dialogs[i] = null;
            leave.run();
        });
        AlertDialog dialog = b.create();
        dialog.setCanceledOnTouchOutside(false);
        dialog.show();
        dialogs[i] = dialog;
    }

    /** `button`: 0 default, 1 alternate, 2 other, 3 none. */
    private void answer(int i, int button) {
        dialogs[i] = null;
        try {
            Files.write(new File(dir, "answer-" + i).toPath(), Integer.toString(button).getBytes(StandardCharsets.US_ASCII));
        } catch (IOException e) {
            Log.w("iDroid", "cannot answer iOS", e);
            return;
        }
        Installer.signal(new File(dir, "app-open"), (byte) 'A');
    }
}
