// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/**
 * IpaEngine's settings: theme, language, graphics, running in the background, stopping iOS,
 * sharing logs, the version with a check for updates, and the licenses. iDroid's settings (SettingsActivity) stay in the app
 * for MainActivity's own links.
 */
public final class IpaSettingsActivity extends Activity {
    private static final String UPSTREAM = "https://github.com/tiann/iDroid";

    private Ui ui;
    private LinearLayout body;
    private TextView updateDetail;  // under the version: what the check for updates found
    private boolean checking;
    private boolean experimentPage;

    @Override
    protected void attachBaseContext(android.content.Context base) {
        super.attachBaseContext(AppLanguage.wrap(ThemePrefs.wrap(base)));
    }

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        ui = new Ui(this);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(ui.bg);
        body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        HomeActivity.padForBars(body, ui.dp(16), ui.dp(16));
        scroll.addView(body);
        setContentView(scroll);
    }

    @Override
    protected void onResume() {
        super.onResume();
        render();  // the battery setting may have changed meanwhile
    }

    private void render() {
        body.removeAllViews();
        if (experimentPage) { renderExperiments(); return; }
        TextView title = ui.label(body, getString(R.string.settings_title), 28, ui.textPrimary);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(ui.dp(8), ui.dp(8), 0, ui.dp(4));

        LinearLayout g = ui.card(body, getString(R.string.ipa_settings_general));
        String[] themes = {getString(R.string.theme_system), getString(R.string.theme_light), getString(R.string.theme_dark)};
        ui.row(g, getString(R.string.settings_theme), themes[ThemePrefs.mode(this)], v ->
                ui.choose(getString(R.string.settings_theme), themes, ThemePrefs.mode(this), which -> {
                    ThemePrefs.setMode(this, which);
                    recreate();
                }));
        ui.row(g, getString(R.string.settings_language), AppLanguage.summary(this), v ->
                ui.choose(getString(R.string.settings_language), AppLanguage.labels(this), AppLanguage.selected(this), which -> {
                    AppLanguage.save(this, AppLanguage.TAGS[which]);
                    IosFiles.rootsChanged(this);
                    recreate();
                }));

        g = ui.card(body, getString(R.string.setup_ios));
        SharedPreferences display = getSharedPreferences(PhoneDisplay.PREFS, MODE_PRIVATE);
        String[] graphics = {getString(R.string.ipa_graphics_sharp), getString(R.string.ipa_graphics_fast)};
        int now = display.getInt(PhoneDisplay.SCALE, 3) == 2 ? 1 : 0;
        ui.row(g, getString(R.string.ipa_graphics), graphics[now], v ->
                ui.choose(getString(R.string.ipa_graphics), graphics, now, which -> {
                    if (which == now) return;
                    display.edit().putInt(PhoneDisplay.SCALE, which == 1 ? 2 : 3).commit();
                    Toast.makeText(this, R.string.ipa_graphics_next, Toast.LENGTH_LONG).show();
                    render();
                }));
        ui.switchRow(g, getString(R.string.settings_performance), getString(R.string.settings_performance_detail),
                PerformanceOverlay.enabled(this), (button, checked) -> PerformanceOverlay.setEnabled(this, checked));
        ui.row(g, "Version History & Experiments", "Reversible boot-scoped performance settings", v -> {
            experimentPage = true;
            render();
        });
        boolean battery = Setup.batteryUnrestricted(this);
        ui.row(g, getString(R.string.battery_item), getString(battery ? R.string.battery_off : R.string.battery_on),
                v -> allowBackground());
        ui.row(g, getString(R.string.ipa_settings_stop), getString(R.string.ipa_settings_stop_detail), v -> confirmStop());
        if (GuestPrepOutcome.failed(this)) ui.text(body, GuestPrepOutcome.summary(this), 13, ui.error, ui.dp(12));
        if (!ExperimentState.failureSummary(this).isEmpty())
            ui.text(body, ExperimentState.failureSummary(this), 13, ui.error, ui.dp(12));
        ui.row(g, getString(R.string.settings_logs), getString(R.string.settings_logs_detail), v -> confirmLogs());

        g = ui.card(body, getString(R.string.ipa_settings_about));
        versionRow(g);
        ui.row(g, getString(R.string.ipa_settings_upstream, getString(R.string.upstream_version)), UPSTREAM.substring("https://".length()),
                v -> UpdateCheck.open(this, UPSTREAM));
        ui.row(g, getString(R.string.settings_licenses), "GPL-3.0-or-later", v -> showLicenses());
        ui.text(body, getString(R.string.licenses_body), 13, ui.textSecondary, ui.dp(12));
        ui.text(body, getString(R.string.about_firmware), 13, ui.textSecondary, ui.dp(8));
    }

    private final java.util.Set<String> collapsedVersions=new java.util.HashSet<>();
    private LinearLayout experimentSection(String version) {
        LinearLayout card=ui.card(body,null);
        LinearLayout content=new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        boolean collapsed=collapsedVersions.contains(version);
        ui.row(card,version,collapsed?"Expand":"Collapse",v->{
            if(!collapsedVersions.add(version)) collapsedVersions.remove(version);
            render();
        });
        card.addView(content,new LinearLayout.LayoutParams(-1,-2));
        content.setVisibility(collapsed?View.GONE:View.VISIBLE);
        return content;
    }
    private void renderExperiments() {
        ui.row(body, getString(R.string.settings_title), "", v -> {
            experimentPage = false;
            render();
        });
        TextView title = ui.label(body, "Version History & Experiments", 24, ui.textPrimary);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        ExperimentState.migrate(this);
        LinearLayout keyboard=experimentSection("v0.3.1");
        ui.text(keyboard,"Standard keyboard (built-in; original fix not isolated).",13,ui.textSecondary,ui.dp(12));
        LinearLayout g = experimentSection("v0.3.2");
        ui.switchRow(g, "Preload iOS files", "Experimental; no speedup established. Restarts iOS to apply.",
                LazyStore.preload(this), (button, checked) -> {
                    LazyStore.setPreload(this, checked);
                    render();
                });
        ui.text(g, ExperimentState.preloadSummary(this), 13, ui.textSecondary, ui.dp(12));
        LinearLayout fps=experimentSection("v0.3.3");
        ui.text(fps,"Live FPS overlay — available on the main Settings screen.",13,ui.textSecondary,ui.dp(12));
        java.util.Map<String,LinearLayout> sections=new java.util.LinkedHashMap<>();
        for(int i=0;i<ExperimentState.KEYS.length;i++) {
            final int feature=i;
            if(i==1) {
                LinearLayout logs=experimentSection("v0.3.5–17");
                ui.switchRow(logs,getString(R.string.ipa_performance_logging),getString(R.string.ipa_performance_logging_detail),
                    PerformanceCapture.selected(this),(button,checked)->{PerformanceCapture.select(this,checked);render();});
                ui.text(logs, ExperimentState.recorderSummary(this), 13, ui.textSecondary, ui.dp(12));
            }
            if(i==3) {
                LinearLayout fixed=experimentSection("v0.3.16");
                ui.text(fixed,"Thread precedence and initial app QoS remain fixed compatibility behavior.",13,ui.textSecondary,ui.dp(12));
                LinearLayout retired=experimentSection("v0.4.0");
                ui.text(retired,"iDroid v0.13 graphics reverted; not shipped.",13,ui.textSecondary,ui.dp(12));
            }
            String version=ExperimentState.VERSIONS[i];
            LinearLayout section=sections.get(version);
            if(section==null){section=experimentSection(version);sections.put(version,section);}
            ui.switchRow(section,ExperimentState.LABELS[i], i==1?"Previously activated on S20; restarts iOS to apply.":"Experimental; no isolated speedup established. Restarts iOS to apply.",
                ExperimentState.selected(this,i),(button,checked)->{ExperimentState.select(this,feature,checked);render();});
            ui.text(section,ExperimentState.featureSummary(this,i),13,ui.textSecondary,ui.dp(12));
        }
        ui.text(sections.get("v0.4.1"),"ABI and launch-job migration remain enabled. Unverified legacy automatic optimizations default off.",13,ui.textSecondary,ui.dp(12));
        g=ui.card(body,null);
        if (ExperimentState.pending(this)) {
            ui.row(g, "Restart iOS to apply", "Stops and restarts iOS with the selected settings.",
                v -> new AlertDialog.Builder(this).setTitle("Restart iOS to apply")
                    .setMessage("Stop iOS? Unsaved in-app work may be lost.")
                    .setNegativeButton(android.R.string.cancel, null)
                    .setPositiveButton(R.string.running_stop, (d,w) ->
                        StopRuntime.engine(this, () -> {
                            new Thread(() -> {
                                Kernel.boot(getApplicationContext());
                                runOnUiThread(this::render);
                            }, "experiment-restart").start();
                        })).show());
        }
        ui.row(g, "Reset experiments", "Restore experimental defaults without deleting data.", v -> {
            LazyStore.setPreload(this, false);
            PerformanceCapture.select(this,false);
            for(int i=0;i<ExperimentState.KEYS.length;i++) ExperimentState.select(this,i,false);
            render();
        });
    }

    /** The version, a small button that checks for updates beside it, and the check's result under it. */
    private void versionRow(LinearLayout group) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(ui.dp(16), ui.dp(12), ui.dp(16), ui.dp(12));
        LinearLayout words = new LinearLayout(this);
        words.setOrientation(LinearLayout.VERTICAL);
        ui.label(words, getString(R.string.settings_version, UpdateCheck.currentVersion(this)), 16, ui.textPrimary)
                .setTypeface(Typeface.DEFAULT_BOLD);
        updateDetail = ui.label(words, checking ? getString(R.string.update_checking) : "", 13, ui.textSecondary);
        updateDetail.setVisibility(checking ? View.VISIBLE : View.GONE);
        row.addView(words, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));

        TextView check = new TextView(this);
        check.setText(R.string.settings_update);
        check.setTextSize(12);
        check.setTextColor(ui.accent);
        check.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        check.setPadding(ui.dp(12), ui.dp(7), ui.dp(12), ui.dp(7));
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(ui.accent & 0x00FFFFFF | 0x1F000000);
        shape.setCornerRadius(ui.dp(16));
        check.setBackground(new RippleDrawable(ColorStateList.valueOf(ui.accent & 0x00FFFFFF | 0x33000000), shape, shape));
        check.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override
            public void onInitializeAccessibilityNodeInfo(View v, android.view.accessibility.AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(v, info);
                info.setClassName(android.widget.Button.class.getName());
            }
        });
        check.setOnClickListener(v -> checkUpdate());
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        at.setMarginStart(ui.dp(12));
        row.addView(check, at);
        group.addView(row);
    }

    /** Asks GitHub for a newer release: says what it found under the version, and offers a newer one in the dialog. */
    private void checkUpdate() {
        if (checking) return;
        checking = true;
        found(getString(R.string.update_checking), ui.textSecondary);
        UpdateCheck.check(this, (newer, error) -> {
            checking = false;
            if (isFinishing() || isDestroyed()) return;
            if (newer != null) {
                found(getString(R.string.update_available, newer.version), ui.ok);
                UpdateCheck.offer(this, newer, false);
            } else if (error == null || error.equals("HTTP 404")) {  // 404: the project has no release yet
                found(getString(R.string.update_latest, UpdateCheck.currentVersion(this)), ui.ok);
            } else {
                found(getString(R.string.update_failed, error), ui.error);
            }
        });
    }

    private void found(String text, int color) {
        updateDetail.setText(text);
        updateDetail.setTextColor(color);
        updateDetail.setVisibility(View.VISIBLE);
    }

    private void allowBackground() {
        try {
            startActivity(new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                    Uri.parse("package:" + getPackageName())));
        } catch (RuntimeException e) {
            try {
                startActivity(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
            } catch (RuntimeException ignored) {
                Toast.makeText(this, R.string.battery_on, Toast.LENGTH_LONG).show();
            }
        }
    }

    private void confirmStop() {
        new AlertDialog.Builder(this)
                .setTitle(R.string.ipa_settings_stop)
                .setMessage(R.string.ipa_settings_stop_confirm)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.running_stop, (d, w) -> StopRuntime.run(this))
                .show();
    }

    /** Shares the logs; while an app is recorded (RecordLog) it first says what they can hold. */
    private void confirmLogs() {
        if (RecordLog.app(this) == null) {
            shareLogs();
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle(getString(R.string.record_title, RecordLog.name(this)))
                .setMessage(R.string.record_warning)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.record_send, (d, w) -> shareLogs())
                .show();
    }

    /** Collects the logs' ZIP on a thread, then opens the share sheet. */
    private void shareLogs() {
        Toast.makeText(this, R.string.ipa_settings_collecting, Toast.LENGTH_SHORT).show();
        android.content.Context app = getApplicationContext();
        new Thread(() -> {
            File zip;
            try {
                zip = LogShare.collect(app);
            } catch (IOException | RuntimeException e) {
                runOnUiThread(() -> Toast.makeText(this, e.toString(), Toast.LENGTH_LONG).show());
                return;
            }
            runOnUiThread(() -> {
                if (!isFinishing() && !isDestroyed()) LogShare.share(this, zip);
            });
        }, "share-logs").start();
    }

    /** The app's license, then the notices of the parts from others, in a scrolling dialog. */
    private void showLicenses() {
        TextView view = new TextView(this);
        view.setText(asset("LICENSE") + "\n\n" + getString(R.string.licenses_notices) + "\n\n" + asset("NOTICES.txt"));
        view.setTextSize(12);
        view.setTypeface(Typeface.MONOSPACE);
        view.setTextColor(ui.textPrimary);
        view.setTextIsSelectable(true);
        view.setPadding(ui.dp(20), ui.dp(8), ui.dp(20), ui.dp(8));
        ScrollView scroll = new ScrollView(this);
        scroll.addView(view);
        new AlertDialog.Builder(this).setTitle(R.string.settings_licenses).setView(scroll)
                .setPositiveButton(android.R.string.ok, null).show();
    }

    /** An asset's text. */
    private String asset(String name) {
        try (InputStream in = getAssets().open(name)) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            return out.toString(StandardCharsets.UTF_8.name());
        } catch (IOException e) {
            return getString(R.string.licenses_missing, name);
        }
    }
}
