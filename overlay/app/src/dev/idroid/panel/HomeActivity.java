// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.ViewOutlineProvider;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import android.window.OnBackInvokedDispatcher;

import java.util.ArrayList;
import java.util.List;

/**
 * IpaEngine's launcher screen. At the top the engine: whether iOS runs, what it uses
 * (EngineUsage, every 3 s while the screen shows) and Stop. Below it the IPAs installed in iOS
 * (IpaApps), each opened with a tap and with a menu to pin it to Android's launcher or
 * uninstall it; the one that runs has a green dot and a button that closes it. Import IPA
 * floats at the bottom: it picks IPA files and installs them (InstallActivity, Installer).
 * While Android's child-process limit is on, a card says so and opens IpaSetupActivity. A phone not set up yet goes to
 * IpaSetupActivity first. OpenActivity starts it with IpaApps.EXTRA_APP for an app it cannot
 * open at once: it opens that app and closes, or says that the app is gone.
 */
public final class HomeActivity extends Activity {
    private static final int ASK_NOTIFICATIONS = 1;

    private static final long USAGE_MS = 3000, FIRST_USAGE_MS = 1000;

    /** An app's row, with what changes while the app runs. */
    private static final class Row {
        IpaApps.App app;
        View dot, close;
        TextView detail;
    }

    private Ui ui;
    private LinearLayout body;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final List<Row> rows = new ArrayList<>();
    private View engineDot, limit;
    private LinearLayout recording;  // the card about a log that is recorded
    private boolean collecting;      // its ZIP is being made
    private TextView engineTitle, engineDetail, memory, processor, processes, storage;
    private Button stop;
    private EngineUsage usage;
    private int measured;  // the round of samples that goes on; 0: none
    private int rounds;
    private boolean stopping, limited, limitHidden;  // limited: Android's child-process limit is on
    private int shown;  // the render that a scan's result is for
    private String look;  // the theme and language the screen was built with

    @Override
    protected void attachBaseContext(android.content.Context base) {
        super.attachBaseContext(AppLanguage.wrap(ThemePrefs.wrap(base)));
    }

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (Setup.needed(this)) {
            startActivity(new Intent(this, IpaSetupActivity.class));
            finish();
            return;
        }
        if (openPinned(getIntent())) return;
        if (Build.VERSION.SDK_INT >= 33) takeBack();
        look = look();
        ui = new Ui(this);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(ui.bg);
        padForBars(root, ui.dp(20), ui.dp(16));

        LinearLayout head = new LinearLayout(this);
        head.setGravity(Gravity.CENTER_VERTICAL);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.mipmap.ic_launcher);
        rounded(logo);
        head.addView(logo, new LinearLayout.LayoutParams(ui.dp(48), ui.dp(48)));
        TextView title = ui.label(head, getApplicationInfo().loadLabel(getPackageManager()), 24, ui.textPrimary);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(ui.dp(12), 0, 0, 0);
        title.setLayoutParams(new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        headButton(head, R.drawable.ic_ipa_github, R.string.home_github, v -> UpdateCheck.open(this, UpdateSite.home()));
        headButton(head, R.drawable.ic_ipa_gear, R.string.settings_title,
                v -> startActivity(new Intent(this, IpaSettingsActivity.class)));
        root.addView(head);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(0, 0, 0, ui.dp(96));  // the last row scrolls clear of the button
        engine(page);
        limit = limit(page);
        recording = ui.card(page, null);
        recording.setPadding(ui.dp(18), ui.dp(2), ui.dp(18), ui.dp(12));
        recording.setVisibility(View.GONE);
        body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        page.addView(body);
        ScrollView scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.addView(page);
        ui.column(page);

        FrameLayout stack = new FrameLayout(this);
        stack.setClipChildren(false);
        stack.addView(scroll);
        FrameLayout.LayoutParams at = new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, ui.dp(56),
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        at.bottomMargin = ui.dp(8);
        stack.addView(importButton(), at);
        root.setClipChildren(false);
        root.addView(stack, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(root);

        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, ASK_NOTIFICATIONS);
        if (saved == null) install(getIntent());
        UpdateCheck.onLaunch(this);  // a newer release on GitHub: offered in a dialog
    }

    /** Import IPA: a pill in the accent, over the list. */
    private View importButton() {
        int on = Color.luminance(ui.accent) > 0.3f ? Color.BLACK : Color.WHITE;
        LinearLayout b = new LinearLayout(this);
        b.setGravity(Gravity.CENTER_VERTICAL);
        b.setPadding(ui.dp(20), 0, ui.dp(26), 0);
        b.setBackground(pill(ui.accent, on));
        b.setElevation(ui.dp(6));
        ImageView plus = new ImageView(this);
        plus.setImageResource(R.drawable.ic_ipa_add);
        plus.setColorFilter(on);
        b.addView(plus, new LinearLayout.LayoutParams(ui.dp(24), ui.dp(24)));
        TextView t = ui.label(b, getText(R.string.home_import), 17, on);
        t.setTypeface(medium());
        t.setPadding(ui.dp(10), 0, 0, 0);
        b.setOnClickListener(v -> InstallActivity.pick(this));
        b.setContentDescription(getText(R.string.home_import));
        return b;
    }

    private static Typeface medium() {
        return Typeface.create("sans-serif-medium", Typeface.NORMAL);
    }

    /** A fully rounded shape in `fill` whose touch ripple is in `ink`. */
    private Drawable pill(int fill, int ink) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setCornerRadius(ui.dp(28));
        return new RippleDrawable(ColorStateList.valueOf(faint(ink, 0x33)), shape, shape);
    }

    private static int faint(int color, int alpha) {
        return color & 0x00FFFFFF | alpha << 24;
    }

    private View dot(int color, int ring) {
        View v = new View(this);
        GradientDrawable d = new GradientDrawable();
        d.setShape(GradientDrawable.OVAL);
        d.setColor(color);
        if (ring != 0) d.setStroke(ui.dp(2.5f), ring);
        v.setBackground(d);
        return v;
    }

    /** The engine's card: its state and Stop, and under them the four numbers. */
    private void engine(LinearLayout page) {
        LinearLayout card = ui.card(page, null);
        card.setPadding(ui.dp(18), ui.dp(16), ui.dp(18), ui.dp(16));
        LinearLayout top = new LinearLayout(this);
        top.setGravity(Gravity.CENTER_VERTICAL);
        engineDot = dot(ui.textSecondary, 0);
        LinearLayout.LayoutParams dp = new LinearLayout.LayoutParams(ui.dp(10), ui.dp(10));
        dp.setMarginEnd(ui.dp(12));
        top.addView(engineDot, dp);
        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        engineTitle = ui.label(texts, getText(R.string.engine_off), 17, ui.textPrimary);
        engineTitle.setTypeface(medium());
        engineDetail = ui.label(texts, getText(R.string.engine_off_detail), 13, ui.textSecondary);
        engineDetail.setSingleLine(true);
        engineDetail.setEllipsize(android.text.TextUtils.TruncateAt.END);
        top.addView(texts, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        stop = new Button(this);
        stop.setAllCaps(false);
        stop.setText(R.string.running_stop);
        stop.setTextColor(ui.error);
        stop.setTypeface(medium());
        stop.setBackground(pill(faint(ui.error, 0x1F), ui.error));
        stop.setStateListAnimator(null);
        stop.setMinWidth(0);
        stop.setMinimumWidth(0);
        stop.setPadding(ui.dp(18), 0, ui.dp(18), 0);
        stop.setVisibility(View.GONE);
        stop.setOnClickListener(v -> stopEngine());
        top.addView(stop, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, ui.dp(40)));
        card.addView(top);

        LinearLayout numbers = new LinearLayout(this);
        memory = number(numbers, R.string.engine_memory);
        processor = number(numbers, R.string.engine_processor);
        processes = number(numbers, R.string.engine_processes);
        storage = number(numbers, R.string.engine_storage);
        card.addView(numbers, ui.wrap(ui.dp(16)));
    }

    /** One of the engine's numbers over its name. */
    private TextView number(LinearLayout line, int name) {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        TextView value = ui.label(column, "\u2013", 17, ui.textPrimary);
        value.setTypeface(medium());
        value.setSingleLine(true);
        TextView label = ui.label(column, getText(name), 12, ui.textSecondary);
        label.setSingleLine(true);
        label.setEllipsize(android.text.TextUtils.TruncateAt.END);
        line.addView(column, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        return value;
    }

    /** The card about Android's child-process limit; shown by onResume while the limit is on. */
    private View limit(LinearLayout page) {
        LinearLayout card = ui.card(page, null);
        card.setPadding(ui.dp(18), ui.dp(2), ui.dp(18), ui.dp(12));
        ui.check(card, getText(R.string.limit_title), getString(R.string.limit_text), ui.warn);
        LinearLayout buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.END);
        limitButton(buttons, R.string.limit_later, ui.textSecondary, v -> {
            limitHidden = true;
            limit.setVisibility(View.GONE);
        });
        limitButton(buttons, R.string.limit_fix, ui.accent, v -> startActivity(new Intent(this, IpaSetupActivity.class)));
        card.addView(buttons, ui.wrap(ui.dp(6)));
        card.setVisibility(View.GONE);
        return card;
    }

    // ---- a log of one app (RecordLog) ----

    /** Shows the card while an app is recorded: what to do, Discard, and Stop and share. */
    private void showRecording() {
        String name = RecordLog.name(this);
        recording.setVisibility(name == null ? View.GONE : View.VISIBLE);
        if (name == null) return;
        recording.removeAllViews();
        ui.check(recording, getString(R.string.record_title, name), getString(R.string.record_text), ui.info);
        LinearLayout buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.END);
        if (collecting) {
            limitButton(buttons, R.string.ipa_settings_collecting, ui.textSecondary, null);
        } else {
            limitButton(buttons, R.string.record_discard, ui.textSecondary, v -> stopRecording(false));
            limitButton(buttons, R.string.record_share, ui.accent, v -> stopRecording(true));
        }
        recording.addView(buttons, ui.wrap(ui.dp(6)));
    }

    private void confirmRecord(IpaApps.App app) {
        if (!RuntimeLogging.enabled(this)) {
            Toast.makeText(this, R.string.ipa_runtime_logging_disabled, Toast.LENGTH_LONG).show();
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle(getString(R.string.record_confirm, app.name))
                .setMessage(R.string.record_detail)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.record_start, (d, w) -> record(app))
                .show();
    }

    /** Stops iOS and opens `app` in a new one that records it. */
    private void record(IpaApps.App app) {
        stopThen(() -> new Thread(() -> {
            boolean on = RecordLog.set(getApplicationContext(), app);
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                showRecording();
                if (on) IpaApps.open(this, app, false);
                else Toast.makeText(this, R.string.record_failed, Toast.LENGTH_LONG).show();
            });
        }, "record-log").start());
    }

    /** Ends the recording and iOS with it; then offers to share the logs, or deletes the recorded one. */
    private void stopRecording(boolean share) {
        android.content.Context app = getApplicationContext();
        if (!stopThen(() -> new Thread(() -> {
            java.io.File zip = null;
            String error = null;
            if (share) {
                try {
                    zip = LogShare.collect(app);
                } catch (java.io.IOException | RuntimeException e) {
                    error = e.toString();
                }
            }
            if (error == null) RecordLog.clear(app);  // a failed one can be tried again
            java.io.File ready = zip;
            String failed = error;
            runOnUiThread(() -> {
                collecting = false;
                if (isFinishing() || isDestroyed()) return;
                showRecording();
                if (failed != null) Toast.makeText(this, failed, Toast.LENGTH_LONG).show();
                if (ready != null) confirmShare(ready);
            });
        }, "stop-recording").start())) return;
        collecting = share;
        showRecording();
    }

    private void confirmShare(java.io.File zip) {
        new AlertDialog.Builder(this)
                .setTitle(getString(R.string.record_ready, Setup.bytes(zip.length())))
                .setMessage(R.string.record_warning)
                .setCancelable(false)
                .setNegativeButton(R.string.record_discard, (d, w) -> zip.delete())
                .setPositiveButton(R.string.record_send, (d, w) -> LogShare.share(this, zip))
                .show();
    }

    private void limitButton(LinearLayout line, int text, int color, View.OnClickListener click) {
        TextView t = ui.label(line, getText(text), 15, color);
        t.setTypeface(medium());
        t.setGravity(Gravity.CENTER);
        t.setPadding(ui.dp(16), 0, ui.dp(16), 0);
        t.setBackground(pill(0, color));
        t.setOnClickListener(click);
        t.setLayoutParams(new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, ui.dp(44)));
    }

    // ---- what the engine uses ----

    /** Samples until onPause, on a thread of its own. */
    private void measure() {
        int round = measured = ++rounds;
        usage = new EngineUsage();
        main.post(() -> sample(round, usage, true));
    }

    private void sample(int round, EngineUsage from, boolean first) {
        if (round != measured) return;
        new Thread(() -> {
            EngineUsage.Sample s = from.sample();
            String current = IpaApps.current(this);
            main.post(() -> {
                if (round != measured) return;
                show(s, current);
                main.postDelayed(() -> sample(round, from, false), first ? FIRST_USAGE_MS : USAGE_MS);
            });
            if (!first) return;
            long files = EngineUsage.storage(this);
            main.post(() -> {
                if (round == measured) storage.setText(Setup.bytes(files));
            });
        }, "engine-usage").start();
    }

    private void show(EngineUsage.Sample s, String current) {
        Row open = null;
        for (Row r : rows) {
            boolean runs = s.ios && r.app.id.equals(current) && s.runs(r.app.program);
            if (runs) open = r;
            r.dot.setVisibility(runs ? View.VISIBLE : View.GONE);
            r.close.setVisibility(runs ? View.VISIBLE : View.GONE);
            r.detail.setText(runs ? getText(R.string.home_running) : r.app.id);
            r.detail.setTextColor(runs ? ui.ok : ui.textSecondary);
        }
        ((GradientDrawable) engineDot.getBackground()).setColor(s.ios ? ui.ok : ui.textSecondary);
        engineTitle.setText(s.ios ? R.string.engine_on : R.string.engine_off);
        engineDetail.setText(open != null ? getString(R.string.engine_app, open.app.name)
                : getString(s.ios ? R.string.engine_no_app : R.string.engine_off_detail));
        if (!s.ios) stopping = false;
        stop.setVisibility(s.ios ? View.VISIBLE : View.GONE);
        stop.setEnabled(!stopping);
        stop.setText(stopping ? R.string.engine_stopping : R.string.running_stop);
        memory.setText(Setup.bytes(s.memory));
        processor.setText(s.processor < 0 ? "\u2013" : Math.round(s.processor * 100) + "%");
        processes.setText(String.valueOf(s.processes));
        boolean over = limited && s.processes > EngineUsage.PROCESS_LIMIT;
        processes.setTextColor(over ? ui.warn : ui.textPrimary);
    }

    private void stopEngine() {
        stopThen(() -> { });
    }

    /** Stops iOS, then runs `next` on the main thread. False, with nothing done, if iOS cannot stop now. */
    private boolean stopThen(Runnable next) {
        if (stopping || !StopRuntime.engine(this, () -> {
            stopping = false;
            if (measured != 0) measure();
            next.run();
        })) return false;
        stopping = true;
        stop.setEnabled(false);
        stop.setText(R.string.engine_stopping);
        return true;
    }

    private void closeApp(Row r) {
        r.close.setVisibility(View.GONE);
        r.detail.setText(R.string.home_closing);
        new Thread(() -> {
            IpaApps.close(this);
            main.post(MainActivity::finishVisible);
        }, "close-ipa").start();
    }

    @Override
    protected void onPause() {
        super.onPause();
        measured = 0;
    }

    /** A button at the end of the header: an icon, and what it does for a screen reader. */
    private void headButton(LinearLayout head, int icon, int label, View.OnClickListener click) {
        ImageButton b = new ImageButton(this);
        b.setImageResource(icon);
        b.setColorFilter(ui.textSecondary);
        b.setBackground(null);
        b.setContentDescription(getString(label));
        b.setOnClickListener(click);
        head.addView(b, new LinearLayout.LayoutParams(ui.dp(48), ui.dp(48)));
    }

    @android.annotation.TargetApi(33)
    private void takeBack() {
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT,
                this::leave);
    }

    /** Back before Android 13. */
    @Override
    public void onBackPressed() {
        leave();
    }

    /** Back leaves IpaEngine: the iOS app's screen can be behind this one, and is not to show. */
    private void leave() {
        moveTaskToBack(true);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        install(intent);
    }

    /** IPA files from InstallActivity: installs them under InstallDialog, on this screen. */
    private void install(Intent intent) {
        if (ui == null || intent == null || !Installer.ACTION.equals(intent.getAction())) return;
        IpaApps.startIos(this);
        Installer.handle(this, intent);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (ui == null) return;
        if (!look().equals(look)) {  // changed in settings
            recreate();
            return;
        }
        limited = Setup.phantom(this) == Setup.Phantom.ON;
        limit.setVisibility(limited && !limitHidden ? View.VISIBLE : View.GONE);
        showRecording();
        render();  // an import may have finished meanwhile
        measure();
    }

    private String look() {
        return ThemePrefs.mode(this) + " " + AppLanguage.saved(this);
    }

    /**
     * A start with EXTRA_APP: opens that app and finishes, or says that it is gone and leaves
     * the screen below, or a new home screen; false for any other start.
     */
    private boolean openPinned(Intent intent) {
        String id = intent == null ? null : intent.getStringExtra(IpaApps.EXTRA_APP);
        if (id == null) return false;
        new Thread(() -> {
            IpaApps.syncPins(this, IpaApps.list(this));
            IpaApps.App app = IpaApps.find(this, id);
            CharSequence name = app == null ? IpaApps.pinnedName(this, id) : null;
            runOnUiThread(() -> {
                if (app != null) {
                    IpaApps.open(this, app, true);
                    return;
                }
                Toast.makeText(this, name == null ? getString(R.string.home_gone)
                        : getString(R.string.home_gone_shortcut, name), Toast.LENGTH_LONG).show();
                if (isTaskRoot()) startActivity(new Intent(this, HomeActivity.class));
                finish();
            });
        }, "open-pinned").start();
        return true;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        InstallActivity.picked(this, request, result, data);
    }

    /** Lists the apps: read on a thread (plists and icons), shown when it is done. */
    void render() {
        int at = ++shown;
        new Thread(() -> {
            List<IpaApps.App> apps = IpaApps.list(this);
            Bitmap[] icons = new Bitmap[apps.size()];
            for (int i = 0; i < icons.length; i++) icons[i] = IpaApps.icon(apps.get(i));
            runOnUiThread(() -> {
                if (at != shown || isFinishing() || isDestroyed()) return;
                body.removeAllViews();
                rows.clear();
                if (apps.isEmpty()) {
                    empty();
                    return;
                }
                LinearLayout card = ui.card(body, getString(R.string.home_apps));
                for (int i = 0; i < icons.length; i++) row(card, apps.get(i), icons[i]);
                if (measured != 0) measure();  // marks the app that runs
            });
            IpaApps.syncPins(this, apps);
        }, "home-apps").start();
    }

    /** The page with no apps: a large plus, and what to do. */
    private void empty() {
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER_HORIZONTAL);
        page.setPadding(ui.dp(24), ui.dp(56), ui.dp(24), 0);
        ImageView plus = new ImageView(this);
        plus.setImageResource(R.drawable.ic_ipa_add);
        plus.setColorFilter(ui.accent);
        plus.setPadding(ui.dp(20), ui.dp(20), ui.dp(20), ui.dp(20));
        GradientDrawable back = new GradientDrawable();
        back.setColor(faint(ui.accent, 0x1F));
        back.setCornerRadius(ui.dp(24));
        plus.setBackground(back);
        page.addView(plus, new LinearLayout.LayoutParams(ui.dp(80), ui.dp(80)));
        TextView title = ui.label(page, getText(R.string.home_empty_title), 20, ui.textPrimary);
        title.setTypeface(medium());
        title.setPadding(0, ui.dp(18), 0, ui.dp(4));
        title.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView text = ui.label(page, getText(R.string.home_empty), 15, ui.textSecondary);
        text.setGravity(Gravity.CENTER_HORIZONTAL);
        body.addView(page);
    }

    private void row(LinearLayout card, IpaApps.App app, Bitmap icon) {
        if (card.getChildCount() > 0) {
            View line = new View(this);
            line.setBackgroundColor(ui.line);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 1);
            lp.setMarginStart(ui.dp(82));
            card.addView(line, lp);
        }
        Row row = new Row();
        row.app = app;
        LinearLayout r = new LinearLayout(this);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPaddingRelative(ui.dp(16), ui.dp(12), ui.dp(6), ui.dp(12));
        r.setOnClickListener(v -> IpaApps.open(this, app, false));
        android.util.TypedValue ripple = new android.util.TypedValue();
        getTheme().resolveAttribute(android.R.attr.selectableItemBackground, ripple, true);
        r.setBackgroundResource(ripple.resourceId);

        ImageView image = new ImageView(this);
        if (icon != null) image.setImageBitmap(icon);
        else image.setImageResource(R.mipmap.ic_launcher);
        image.setScaleType(ImageView.ScaleType.CENTER_CROP);
        rounded(image);
        FrameLayout picture = new FrameLayout(this);
        picture.addView(image, new FrameLayout.LayoutParams(ui.dp(52), ui.dp(52), Gravity.CENTER));
        row.dot = dot(ui.ok, ui.card);
        row.dot.setVisibility(View.GONE);
        picture.addView(row.dot, new FrameLayout.LayoutParams(ui.dp(16), ui.dp(16), Gravity.BOTTOM | Gravity.END));
        r.addView(picture, new LinearLayout.LayoutParams(ui.dp(56), ui.dp(56)));

        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.setPadding(ui.dp(12), 0, ui.dp(8), 0);
        TextView name = ui.label(texts, app.name, 17, ui.textPrimary);
        name.setTypeface(medium());
        name.setSingleLine(true);
        name.setEllipsize(android.text.TextUtils.TruncateAt.END);
        row.detail = ui.label(texts, app.id, 13, ui.textSecondary);
        row.detail.setSingleLine(true);
        row.detail.setEllipsize(android.text.TextUtils.TruncateAt.END);
        r.addView(texts, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));

        ImageButton close = new ImageButton(this);
        close.setImageResource(R.drawable.ic_ipa_stop);
        close.setColorFilter(ui.error);
        close.setBackground(pill(faint(ui.error, 0x1F), ui.error));
        close.setContentDescription(getString(R.string.home_close, app.name));
        close.setVisibility(View.GONE);
        close.setOnClickListener(v -> closeApp(row));
        row.close = close;
        r.addView(close, new LinearLayout.LayoutParams(ui.dp(40), ui.dp(40)));
        ImageButton more = new ImageButton(this);
        more.setImageResource(R.drawable.ic_ipa_more);
        more.setColorFilter(ui.textSecondary);
        more.setBackground(null);
        more.setContentDescription(getString(R.string.home_more, app.name));
        more.setOnClickListener(v -> menu(v, app, icon));
        r.addView(more, new LinearLayout.LayoutParams(ui.dp(44), ui.dp(48)));
        card.addView(r);
        rows.add(row);
    }

    private void menu(View anchor, IpaApps.App app, Bitmap icon) {
        PopupMenu menu = new PopupMenu(this, anchor);
        menu.getMenu().add(0, 1, 0, R.string.home_pin);
        boolean recorded = app.id.equals(RecordLog.app(this));
        if (!collecting) menu.getMenu().add(0, 3, 1, recorded ? R.string.record_share : R.string.record_menu);
        if (!collecting) menu.getMenu().add(0, 4, 2, "Keyboard options");
        menu.getMenu().add(0, 2, 3, R.string.home_uninstall);
        menu.setOnMenuItemClickListener(item -> {
            if (item.getItemId() == 1) {
                if (!IpaApps.pin(this, app, icon))
                    Toast.makeText(this, R.string.home_pin_unsupported, Toast.LENGTH_LONG).show();
            } else if (item.getItemId() == 3) {
                if (recorded) stopRecording(true);
                else confirmRecord(app);
            } else if (item.getItemId() == 4) {
                keyboardOptions(app);
            } else {
                confirmUninstall(app);
            }
            return true;
        });
        menu.show();
    }

    private void keyboardOptions(IpaApps.App app) {
        android.content.SharedPreferences prefs = NumberPad.prefs(this);
        android.widget.CheckBox trace = new android.widget.CheckBox(this);
        trace.setChecked(prefs.getBoolean("trace", false));
        trace.setText("Log keyboard events without typed text");
        trace.setPadding(ui.dp(8), ui.dp(8), ui.dp(12), ui.dp(8));
        int[] selected = {NumberPad.mode(this)};
        new AlertDialog.Builder(this)
                .setTitle("Keyboard for all iOS apps")
                .setSingleChoiceItems(new String[]{"Standard iOS keyboard", "Number pad  ·  tap 123 to show",
                        "iOS keyboard + speech services"}, selected[0], (d, which) -> selected[0] = which)
                .setView(trace)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton("Restart iOS and open", (d, which) -> stopThen(() -> {
                    if (!prefs.edit().putInt("mode", selected[0]).putBoolean("trace", trace.isChecked()).commit()) {
                        Toast.makeText(this, "Could not save keyboard options", Toast.LENGTH_LONG).show();
                        return;
                    }
                    if (!isFinishing() && !isDestroyed()) IpaApps.open(this, app, false);
                })).show();
    }

    private void confirmUninstall(IpaApps.App app) {
        String detail = getString(R.string.home_uninstall_detail);
        if (IpaApps.isPinned(this, app.id)) detail += "\n\n" + getString(R.string.home_uninstall_shortcut);
        new AlertDialog.Builder(this)
                .setTitle(getString(R.string.home_uninstall_confirm, app.name))
                .setMessage(detail)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.home_uninstall, (d, w) -> {
                    Toast.makeText(this, getString(R.string.home_uninstalling, app.name), Toast.LENGTH_SHORT).show();
                    new Thread(() -> {
                        boolean ok = IpaApps.uninstall(this, app);
                        runOnUiThread(() -> {
                            MainActivity.finishVisible();
                            if (!ok) Toast.makeText(this, R.string.home_uninstall_failed, Toast.LENGTH_LONG).show();
                            if (isFinishing() || isDestroyed()) return;
                            showRecording();  // it may have been this app's
                            render();
                        });
                    }, "uninstall-ipa").start();
                })
                .show();
    }

    /** Clips `v` to an app icon's rounded square (iOS's corner). */
    static void rounded(View v) {
        v.setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View view, Outline o) {
                o.setRoundRect(0, 0, view.getWidth(), view.getHeight(), view.getWidth() * 0.225f);
            }
        });
        v.setClipToOutline(true);
    }

    /** Pads `v` by `side` and `extra`, plus the system bars where the app draws behind them. */
    static void padForBars(View v, int side, int extra) {
        v.setPadding(side, extra, side, extra);
        v.setOnApplyWindowInsetsListener((view, insets) -> {
            int left, top, right, bottom;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets b = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                left = b.left; top = b.top; right = b.right; bottom = b.bottom;
            } else {
                left = insets.getSystemWindowInsetLeft();
                top = insets.getSystemWindowInsetTop();
                right = insets.getSystemWindowInsetRight();
                bottom = insets.getSystemWindowInsetBottom();
            }
            view.setPadding(left + side, top + extra, right + side, bottom + extra);
            return insets;
        });
    }
}
