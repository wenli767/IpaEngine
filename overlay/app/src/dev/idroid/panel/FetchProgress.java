// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * What the lazy store does, over iOS (files/store.progress, written by fwprep store): a small label
 * while it downloads (FetchBadge), and a dialog when it cannot reach its source. Hide closes the
 * dialog until the next error. While the start screen shows, that has the progress (StartScreen)
 * and both stay away.
 */
final class FetchProgress {
    /** A failed fetch this recent (ms) shows the dialog's error line. */
    private static final long ERROR_SHOWN_MS = 10_000;
    /** The start screen is there by then, if one comes. */
    private static final long FIRST_LOOK_MS = 1500;

    /** The store's progress (tools/fwprep/progress.go). */
    static final class State {
        final long done, total, fetched, lastError;
        final boolean ended;

        private State(long[] v) {
            done = v[0];
            total = v[1];
            fetched = v[2];
            lastError = v[3];
            ended = v[4] != 0;
        }

        boolean failing() {
            return lastError > 0 && System.currentTimeMillis() - lastError < ERROR_SHOWN_MS;
        }

        boolean prefetching() {
            return !ended && total > 0 && done < total;
        }
    }

    /**
     * The parts iOS asks for by itself, which are in no profile: says so with the MB since the
     * first look, while they come. One thread.
     */
    static final class OnDemand {
        /** A pause this long (ms) between two fetches is still the same download. */
        private static final long PAUSE_MS = 4000;
        private long first = -1, last, grewAt;

        /** The MB fetched so far, or -1 when nothing is being fetched. */
        long megabytes(State s) {
            long now = android.os.SystemClock.uptimeMillis();
            if (first < 0 || s.fetched < last) {
                first = last = s.fetched;
                return -1;
            }
            if (s.fetched > last) {
                last = s.fetched;
                grewAt = now;
            }
            return grewAt != 0 && now - grewAt < PAUSE_MS ? last - first >> 20 : -1;
        }
    }

    private final Activity activity;
    private final FetchBadge badge;
    private final Handler main = new Handler(Looper.getMainLooper());
    private AlertDialog dialog;
    private ProgressBar bar;
    private TextView line, error;
    private boolean hidden;
    private boolean failed;  // at the last look
    private boolean shown;   // iOS's app is on screen, no start screen

    private FetchProgress(Activity a, PerformanceOverlay performance) {
        activity = a;
        badge = new FetchBadge(a, performance);
    }

    /** Starts watching the store for `a` until stop. */
    static FetchProgress attach(Activity a, PerformanceOverlay performance) {
        FetchProgress p = new FetchProgress(a, performance);
        p.main.postDelayed(p.tick, FIRST_LOOK_MS);
        return p;
    }

    void stop() {
        main.removeCallbacks(tick);
        if (dialog != null) dialog.dismiss();
        dialog = null;
    }

    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            update();
            main.postDelayed(this, 500);
        }
    };

    private void update() {
        State s = read(activity);
        if (s == null || BootAnimation.showing() || activity.isFinishing() || activity.isDestroyed()) {
            shown = false;
            badge.reset();
            if (dialog != null) dialog.dismiss();
            dialog = null;
            return;
        }
        if (!shown) WebParts.appShown(activity);
        shown = true;
        long done = s.done, total = s.total;
        boolean failing = s.failing();
        if (failing && !failed) hidden = false;  // a new loss of the connection
        failed = failing;
        if (failing) badge.hide();
        else badge.update(s);
        if (hidden || !failing) {
            if (dialog != null) dialog.dismiss();
            dialog = null;
            return;
        }
        if (dialog == null) show();
        int permille = total > 0 ? (int) Math.min(1000, done * 1000 / total) : 0;
        bar.setIndeterminate(total == 0);
        bar.setProgress(permille);
        line.setText(total > 0 ? activity.getString(R.string.fetch_progress, permille / 10, mb(done), mb(total))
                : activity.getString(R.string.fetch_waiting));
        error.setVisibility(failing ? TextView.VISIBLE : TextView.GONE);
    }

    private void show() {
        Ui ui = new Ui(activity);
        LinearLayout body = new LinearLayout(activity);
        body.setOrientation(LinearLayout.VERTICAL);
        int pad = ui.dp(24);
        body.setPadding(pad, ui.dp(8), pad, 0);
        bar = ui.progress(body, 0);
        line = ui.label(body, "", 14, ui.textSecondary);
        line.setPadding(0, ui.dp(8), 0, 0);
        error = ui.label(body, LazyStore.missing(activity), 14, ui.error);
        error.setPadding(0, ui.dp(8), 0, 0);
        dialog = new AlertDialog.Builder(activity)
                .setTitle(R.string.fetch_title)
                .setView(body)
                .setCancelable(false)
                .setPositiveButton(R.string.fetch_hide, (d, w) -> {
                    hidden = true;
                    dialog = null;
                })
                .show();
    }

    /** DONE TOTAL FETCHED LASTERROR ENDED, or null when the store has written nothing. */
    static State read(Context c) {
        File file = new File(Kernel.home(c), "store.progress");
        try {
            String[] f = new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8).trim().split(" ");
            if (f.length < 5) return null;
            long[] v = new long[5];
            for (int i = 0; i < 5; i++) v[i] = Long.parseLong(f[i]);
            return new State(v);
        } catch (java.io.IOException | NumberFormatException e) {
            return null;
        }
    }

    private static String mb(long bytes) {
        return String.valueOf(bytes >> 20);
    }
}
