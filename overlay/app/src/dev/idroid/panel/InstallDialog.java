// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.app.Dialog;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.ClipDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Build;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/**
 * The dialog of an IPA import, in place of iDroid's installation history: each IPA picked
 * with a progress bar, its stage and its percentage. Unpacking is measured in bytes against
 * the payload's size; iOS's steps (checking, moving, registering) follow at fixed points.
 * While iOS downloads parts of itself, the stage says so with the percentage or the MB, and a
 * note tells that iOS's first start takes longer. Cancel stops the jobs not yet
 * claimed by iOS. When all are installed it closes and the home screen lists the new apps; a
 * failure, or a note of what was left out of an app, stays shown until Close.
 *
 * Also the worker's side of it (Installer): each job's payload size, its encrypted extensions
 * that were left out, and the cancel requests.
 */
final class InstallDialog {
    /** Thrown on the worker when the job being unpacked was cancelled. */
    static final class Cancelled extends IOException {
        Cancelled() { super("cancelled"); }
    }

    private static final Map<String, Long> totals = new ConcurrentHashMap<>();
    private static final Map<String, String> leftOut = new ConcurrentHashMap<>();
    private static final Set<String> cancels = ConcurrentHashMap.newKeySet();

    /** Now, as job IDs begin: the jobs made from here on sort after it. */
    static String stamp() {
        return new SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.ROOT).format(new Date());
    }

    /** The job's payload size, uncompressed (0: unknown, the bar then runs without a value). */
    static void total(String id, long bytes) {
        if (bytes > 0) totals.put(id, bytes);
    }

    /** The extensions the job's app is installed without, one to a line. */
    static void leftOut(String id, String names) {
        leftOut.put(id, names);
    }

    static boolean cancelled(String id) {
        return cancels.contains(id);
    }

    /** On the worker: stops the job's unpacking if it was cancelled. */
    static void checkCancel(String id) throws Cancelled {
        if (cancels.contains(id)) throw new Cancelled();
    }

    /** Removes a cancelled job's record and receipt, so no history keeps it. */
    static void forget(File home, String id) {
        new File(home, "root/private/var/idroid/install-jobs/" + id).delete();
        new File(home, "root/private/var/mobile/Media/iDroidInbox/.results/" + id).delete();
        cancels.remove(id);
        totals.remove(id);
        leftOut.remove(id);
    }

    static void show(Activity a, String since) {
        if (!a.isFinishing() && !a.isDestroyed()) new InstallDialog(a, since).open();
    }

    private final Activity activity;
    private final String since;
    private final InstallJobs jobs;
    private final Ui ui;
    private final Dialog dialog;
    private final android.os.Handler main = new android.os.Handler(android.os.Looper.getMainLooper());
    private LinearLayout rows;
    private TextView title, subtitle;
    private Button action;
    private String last;
    private String fetching;  // what the lazy store does, or null
    private final FetchProgress.OnDemand onDemand = new FetchProgress.OnDemand();
    private boolean closing, finished;
    private long opened;

    private InstallDialog(Activity a, String since) {
        activity = a;
        this.since = since;
        ui = new Ui(a);
        jobs = new InstallJobs(Device.current(a).home(a));
        dialog = new Dialog(a, R.style.Idroid_Dialog);
    }

    private void open() {
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setCancelable(false);
        LinearLayout card = new LinearLayout(activity);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(ui.dp(22), ui.dp(22), ui.dp(22), ui.dp(18));

        LinearLayout head = new LinearLayout(activity);
        head.setGravity(Gravity.CENTER_VERTICAL);
        ImageView logo = new ImageView(activity);
        logo.setImageResource(R.mipmap.ic_launcher);
        HomeActivity.rounded(logo);
        head.addView(logo, new LinearLayout.LayoutParams(ui.dp(44), ui.dp(44)));
        LinearLayout titles = new LinearLayout(activity);
        titles.setOrientation(LinearLayout.VERTICAL);
        titles.setPadding(ui.dp(14), 0, 0, 0);
        title = ui.label(titles, activity.getString(R.string.install_title), 20, ui.textPrimary);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        subtitle = ui.label(titles, activity.getString(R.string.install_preparing), 13, ui.textSecondary);
        head.addView(titles, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        card.addView(head);

        ScrollView scroll = new ScrollView(activity);
        rows = new LinearLayout(activity);
        rows.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(rows);
        LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1);
        sp.topMargin = ui.dp(14);
        card.addView(scroll, sp);

        String[] installed = new java.io.File(Kernel.home(activity),
                "root/private/var/containers/Bundle/Application").list();
        if (installed == null || installed.length == 0)  // iOS has never installed an app
            ui.text(card, activity.getText(R.string.install_first_start), 13, ui.textSecondary, ui.dp(14));

        action = new Button(activity);
        action.setAllCaps(false);
        action.setText(android.R.string.cancel);
        action.setTextColor(ui.error);
        GradientDrawable button = new GradientDrawable();
        button.setColor(ui.card);
        button.setCornerRadius(ui.dp(16));
        action.setBackground(button);
        action.setStateListAnimator(null);
        action.setMinHeight(ui.dp(52));
        action.setOnClickListener(v -> {
            if (finished) close();
            else cancel();
        });
        card.addView(action, ui.wrap(ui.dp(16)));

        dialog.setContentView(card);
        Window w = dialog.getWindow();
        w.setBackgroundDrawable(ui.sheet(ui.dp(28)));
        if (Build.VERSION.SDK_INT >= 31) w.setBackgroundBlurRadius(ui.dp(20));
        dialog.show();
        // The short side: the picker may have turned the screen, and the activity turns back.
        android.util.DisplayMetrics m = activity.getResources().getDisplayMetrics();
        int width = Math.min(Math.min(m.widthPixels, m.heightPixels) - ui.dp(40), ui.dp(400));
        w.setLayout(width, ViewGroup.LayoutParams.WRAP_CONTENT);
        opened = android.os.SystemClock.uptimeMillis();
        poll();
    }

    /** Reads the jobs every 400 ms on a thread; renders them on the main thread. */
    private void poll() {
        if (closing || activity.isFinishing() || activity.isDestroyed() || !dialog.isShowing()) return;
        new Thread(() -> {
            List<InstallJobs.Job> mine = new ArrayList<>();
            for (InstallJobs.Job j : jobs.list()) if (j.id.compareTo(since) >= 0) mine.add(j);
            String fetch = fetchText();
            main.post(() -> {
                if (closing || !dialog.isShowing()) return;
                fetching = fetch;
                render(mine);
                main.postDelayed(this::poll, 400);
            });
        }, "install-dialog").start();
    }

    /** The lazy store's prefetch or its error, or null when there is neither. */
    private String fetchText() {
        FetchProgress.State s = FetchProgress.read(activity);
        if (s == null) return null;
        if (s.failing()) return LazyStore.unreachable(activity);
        if (s.prefetching()) return activity.getString(R.string.start_fetching_percent, (int) (100 * s.done / s.total));
        long mb = onDemand.megabytes(s);
        return mb < 0 ? null : activity.getString(R.string.start_fetching_mb, mb);
    }

    private void render(List<InstallJobs.Job> all) {
        // Newest first in the store; in the order picked here.
        java.util.Collections.reverse(all);
        if (all.isEmpty()) {
            // Every job cancelled, or none queued at all (the worker writes them within moments).
            if (android.os.SystemClock.uptimeMillis() - opened > 3000 && !Installer.busy()) close();
            return;
        }
        StringBuilder state = new StringBuilder();
        for (InstallJobs.Job j : all) state.append(j.id).append(j.stage).append(j.bytes).append(j.detail);
        state.append(fetching);
        if (state.toString().equals(last)) return;
        last = state.toString();

        int done = 0, failed = 0;
        boolean note = false;
        rows.removeAllViews();
        for (InstallJobs.Job j : all) {
            boolean ok = "installed".equals(j.stage);
            if (j.finished()) {
                done++;
                if (!ok) failed++;
                else if (leftOut.containsKey(j.id)) note = true;
            }
            row(j, ok);
        }
        finished = done == all.size();
        if (!finished) {
            title.setText(R.string.install_title);
            subtitle.setText(all.size() == 1 ? stageText(all.get(0))
                    : activity.getString(R.string.install_count, done, all.size()));
            return;
        }
        if (failed == 0) {
            title.setText(R.string.install_done);
            subtitle.setText(all.size() == 1 ? all.get(0).name : activity.getString(R.string.install_count, done, all.size()));
            if (note) {
                closeButton();
            } else {
                action.setEnabled(false);
                main.postDelayed(this::close, 900);
            }
        } else {
            title.setText(R.string.install_failed_title);
            subtitle.setText(activity.getString(R.string.install_count, done - failed, all.size()));
            closeButton();
        }
    }

    private void closeButton() {
        action.setEnabled(true);
        action.setText(R.string.install_close);
        action.setTextColor(ui.accent);
    }

    /** One IPA: its name, a bar, the stage at the left and the percentage at the right. */
    private void row(InstallJobs.Job j, boolean ok) {
        LinearLayout item = new LinearLayout(activity);
        item.setOrientation(LinearLayout.VERTICAL);
        item.setPadding(ui.dp(16), ui.dp(14), ui.dp(16), ui.dp(14));
        GradientDrawable back = new GradientDrawable();
        back.setColor(ui.card);
        back.setCornerRadius(ui.dp(18));
        item.setBackground(back);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        if (rows.getChildCount() > 0) lp.topMargin = ui.dp(10);
        rows.addView(item, lp);

        TextView name = ui.label(item, j.name.replaceFirst("(?i)\\.t?ipa$", ""), 16, ui.textPrimary);
        name.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        name.setSingleLine(true);
        name.setEllipsize(android.text.TextUtils.TruncateAt.MIDDLE);

        boolean bad = j.finished() && !ok;
        int percent = percent(j);
        ProgressBar bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(100);
        int color = bad ? ui.error : ok ? ui.ok : ui.accent;
        if (percent < 0) {
            bar.setIndeterminate(true);
            bar.setIndeterminateTintList(ColorStateList.valueOf(color));
        } else {
            bar.setProgressDrawable(track(color));
            bar.setProgress(bad ? 100 : percent);
        }
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ui.dp(8));
        bp.topMargin = ui.dp(10);
        item.addView(bar, bp);

        LinearLayout line = new LinearLayout(activity);
        line.setPadding(0, ui.dp(8), 0, 0);
        TextView stage = ui.label(line, stageText(j), 13, bad ? ui.error : ok ? ui.ok : ui.textSecondary);
        stage.setLayoutParams(new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        if (!bad) {
            String right = percent >= 0 ? percent + "%" : j.bytes > 0 ? Setup.bytes(j.bytes) : "";
            TextView pct = ui.label(line, right, 13, ui.textPrimary);
            pct.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        }
        item.addView(line);
        if (bad && !j.detail.isEmpty()) {
            TextView why = ui.label(item, detail(j.detail), 13, ui.error);
            why.setPadding(0, ui.dp(4), 0, 0);
        }
        String missing = ok ? leftOut.get(j.id) : null;
        if (missing != null) {
            TextView note = ui.label(item, activity.getString(R.string.install_left_out, missing), 13, ui.textSecondary);
            note.setPadding(0, ui.dp(4), 0, 0);
        }
    }

    /** A rounded bar: the line's colour under `color`, clipped to the progress. */
    private Drawable track(int color) {
        GradientDrawable under = new GradientDrawable();
        under.setColor(ui.line);
        under.setCornerRadius(ui.dp(4));
        GradientDrawable over = new GradientDrawable();
        over.setColor(color);
        over.setCornerRadius(ui.dp(4));
        LayerDrawable layers = new LayerDrawable(new Drawable[] {under, new ClipDrawable(over, Gravity.START, ClipDrawable.HORIZONTAL)});
        layers.setId(0, android.R.id.background);
        layers.setId(1, android.R.id.progress);
        return layers;
    }

    /** 0 to 100 through the job's stages; -1 while unpacking a payload of unknown size. */
    private static int percent(InstallJobs.Job j) {
        switch (j.stage) {
            case "queued": return 0;
            case "unpacking": {
                Long total = totals.get(j.id);
                if (total == null) return -1;
                return (int) Math.min(65, 65 * j.bytes / total);
            }
            case "waiting": return 68;
            case "checking": return 75;
            case "moving": return 85;
            case "registering": case "restoring": return 93;
            case "installed": return 100;
            default: return j.finished() ? 100 : 68;
        }
    }

    private String stageText(InstallJobs.Job j) {
        if (fetching != null && !j.finished()) {
            // Unpacking is Android's own work: iOS downloads beside it.
            if (!"unpacking".equals(j.stage) && !"queued".equals(j.stage)) return fetching;
        }
        int res;
        switch (j.stage) {
            case "queued": res = R.string.ipa_queued_job; break;
            case "unpacking": res = R.string.ipa_unpacking; break;
            case "waiting": res = R.string.ipa_waiting; break;
            case "checking": res = R.string.ipa_checking; break;
            case "moving": res = R.string.install_copying; break;
            case "registering": res = R.string.ipa_registering; break;
            case "installed": res = R.string.install_installed; break;
            case "restoring": res = R.string.ipa_restoring; break;
            case "restored": res = R.string.ipa_restored; break;
            case "recovery": res = R.string.ipa_recovery; break;
            case "invalid": res = R.string.ipa_invalid; break;
            case "failed": res = R.string.ipa_failed; break;
            case "unpack_failed": res = R.string.ipa_unpack_failed; break;
            case "interrupted": res = R.string.ipa_interrupted; break;
            case "unknown": res = R.string.ipa_no_receipt; break;
            default: res = R.string.ipa_result_unknown;
        }
        return activity.getString(res);
    }

    private String detail(String s) {
        int problem = InstallHistory.executableProblem(s);
        if (problem != 0) return activity.getString(problem);
        if (s.startsWith("Its Info.plist")) return activity.getString(R.string.ipa_bad_info);
        if (s.startsWith("The IPA file does not have one app")) return activity.getString(R.string.ipa_bad_payload);
        if (s.startsWith("LaunchServices did not")) return activity.getString(R.string.ipa_register_reason);
        if (s.startsWith("Cannot move") || s.startsWith("Cannot preserve")) return activity.getString(R.string.ipa_move_reason);
        if (s.startsWith("Installation was interrupted")) return activity.getString(R.string.ipa_interrupted_reason);
        return s;
    }

    /**
     * Cancels the jobs iOS has not claimed: one queued or unpacking stops on the worker, one
     * already in iOS's inbox is taken back from it. A job iOS is installing goes on.
     */
    private void cancel() {
        action.setEnabled(false);
        new Thread(() -> {
            boolean late = false;
            for (InstallJobs.Job j : jobs.list()) {
                if (j.id.compareTo(since) < 0 || j.finished()) continue;
                switch (j.stage) {
                    case "queued": case "unpacking":
                        cancels.add(j.id);
                        break;
                    case "waiting": {
                        File entry = new File(jobs.inbox, j.id), part = new File(jobs.inbox, j.id + ".part");
                        if (entry.renameTo(part)) {
                            InstallJobs.deletePart(part);
                            forget(jobs.home, j.id);
                        } else if (!part.isDirectory()) {
                            late = true;  // iOS has claimed it
                        } else {
                            cancels.add(j.id);  // still unpacking
                        }
                        break;
                    }
                    default:
                        late = true;
                }
            }
            boolean tooLate = late;
            main.post(() -> {
                if (tooLate) Toast.makeText(activity, R.string.install_cancel_late, Toast.LENGTH_LONG).show();
                if (!closing && dialog.isShowing()) action.setEnabled(true);
                last = null;  // render again
            });
        }, "install-cancel").start();
    }

    /** Closes the dialog; the home screen lists the apps again. */
    private void close() {
        if (closing) return;
        closing = true;
        if (dialog.isShowing()) dialog.dismiss();
        if (activity.isFinishing() || activity.isDestroyed()) return;
        if (activity instanceof HomeActivity) ((HomeActivity) activity).render();
        else activity.startActivity(new Intent(activity, HomeActivity.class).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT));
    }
}
