// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

/**
 * A small label at the top of iOS's screen while the lazy store downloads parts of iOS: the
 * percentage of the parts a start needs, or the MB of those iOS asks for by itself, whose total is
 * not known. A few pieces alone do not show it. Touches go through it to iOS. Main thread.
 */
final class FetchBadge {
    /** A pause this long (ms) between two fetches is still the same download. */
    private static final long PAUSE_MS = 3000;
    /** A download shows once it has gone on this long (ms) or got this much. */
    private static final long SHOWN_AFTER_MS = 1500, SHOWN_AFTER_BYTES = 1 << 20;
    private static final long FADE_MS = 200;

    private final Activity activity;
    private final PerformanceOverlay performance;
    private long first = -1, last, startedAt, grewAt;
    private LinearLayout view;
    private TextView text;

    FetchBadge(Activity a, PerformanceOverlay performance) {
        this.performance = performance;
        activity = a;
    }

    /** Shows, changes or hides the label for the store's state now. */
    void update(FetchProgress.State s) {
        long bytes = downloading(s);
        if (s.prefetching()) grewAt = 0;  // the MB after it are a download of their own
        if (s.prefetching()) show(activity.getString(R.string.start_fetching_percent, (int) (100 * s.done / s.total)));
        else if (bytes >= 1 << 20) show(activity.getString(R.string.start_fetching_mb, bytes >> 20));
        else if (bytes >= 0) show(activity.getString(R.string.fetch_files));
        else hide();
    }

    /** Hides the label and forgets the download: the next look starts counting again. */
    void reset() {
        first = -1;
        hide();
    }

    void hide() {
        if (view == null || view.getTag() == null) return;
        view.setTag(null);
        view.animate().alpha(0).setDuration(FADE_MS).withEndAction(() -> view.setVisibility(View.GONE));
    }

    /** The bytes of the download going on, or -1 when there is none worth showing. */
    private long downloading(FetchProgress.State s) {
        long now = SystemClock.uptimeMillis();
        if (first < 0 || s.fetched < last) {  // the first look, or a new store
            first = last = s.fetched;
            grewAt = 0;
        }
        if (s.fetched > last) {
            if (grewAt == 0 || now - grewAt >= PAUSE_MS) {
                first = last;
                startedAt = now;
            }
            last = s.fetched;
            grewAt = now;
        }
        if (grewAt == 0 || now - grewAt >= PAUSE_MS) return -1;
        return grewAt - startedAt >= SHOWN_AFTER_MS || last - first >= SHOWN_AFTER_BYTES ? last - first : -1;
    }

    private void show(String says) {
        if (view == null) build();
        text.setText(says);
        // Both views are top-centred. Recheck after insets, rotation or a change in text size.
        FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) view.getLayoutParams();
        int margin = top();
        if (params.topMargin != margin) {
            params.topMargin = margin;
            view.requestLayout();
        }
        if (view.getTag() != null) return;
        view.setTag(this);  // shown
        view.setVisibility(View.VISIBLE);
        view.animate().alpha(1).setDuration(FADE_MS).withEndAction(null);
    }

    private void build() {
        Ui ui = new Ui(activity);
        view = new LinearLayout(activity);
        view.setGravity(Gravity.CENTER_VERTICAL);
        view.setPadding(ui.dp(10), ui.dp(5), ui.dp(12), ui.dp(5));
        GradientDrawable back = new GradientDrawable();
        back.setColor(0xCC1C1C1E);
        back.setCornerRadius(ui.dp(16));
        view.setBackground(back);
        ProgressBar wheel = new ProgressBar(activity);
        wheel.setIndeterminateTintList(ColorStateList.valueOf(Color.WHITE));
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(ui.dp(14), ui.dp(14));
        at.setMarginEnd(ui.dp(8));
        view.addView(wheel, at);
        text = new TextView(activity);
        text.setTextSize(12);
        text.setTextColor(Color.WHITE);
        text.setSingleLine();
        view.addView(text);
        view.setAlpha(0);
        activity.addContentView(view, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.CENTER_HORIZONTAL));
    }

    /** Under the status bar and the camera cutout. */
    private int top() {
        WindowInsets insets = activity.getWindow().getDecorView().getRootWindowInsets();
        int bar = 0;
        if (insets != null) {
            bar = Build.VERSION.SDK_INT >= 30 ? insets.getInsetsIgnoringVisibility(
                    WindowInsets.Type.statusBars() | WindowInsets.Type.displayCutout()).top
                    : insets.getStableInsetTop();
        }
        if (performance.isShown()) bar = Math.max(bar, performance.getBottom());
        return bar + Math.round(6 * activity.getResources().getDisplayMetrics().density);
    }
}
