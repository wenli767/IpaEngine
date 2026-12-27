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
        boolean battery = Setup.batteryUnrestricted(this);
        ui.row(g, getString(R.string.battery_item), getString(battery ? R.string.battery_off : R.string.battery_on),
                v -> allowBackground());
        ui.row(g, getString(R.string.ipa_settings_stop), getString(R.string.ipa_settings_stop_detail), v -> confirmStop());
        ui.row(g, getString(R.string.settings_logs), getString(R.string.settings_logs_detail), v -> shareLogs());

        // Each selection remains opt-in and is applied by fwprep at the next iOS boot.
        g = ui.card(body, getString(R.string.ipa_experimental_services));
        int[] order = {2, 3, 1, 4, 0};
        for (int index : order) {
            String id = ExperimentalPrefs.IDS[index];
            String name = ExperimentalPrefs.LABELS[index];
            boolean on = ExperimentalPrefs.on(this, id);
            String summary = ExperimentalPrefs.registered(this, id);
            ui.row(g, name, summary, v -> {
                ExperimentalPrefs.set(this, id, !on);
                Toast.makeText(this, R.string.ipa_experimental_restart, Toast.LENGTH_LONG).show();
                render();
            });
        }
        ui.row(g, getString(R.string.ipa_experimental_reset),
                getString(R.string.ipa_experimental_reset_detail), v -> confirmResetExperiments());

        g = ui.card(body, getString(R.string.ipa_experimental_diagnostics));
        boolean logging = ExperimentalPrefs.logging(this);
        ui.row(g, getString(R.string.ipa_experimental_logging),
                logging ? (ExperimentalLogs.isCapturing() ? "On — " : "On next restart — ")
                        + ExperimentalLogs.status(Kernel.home(this)) : "Off",
                v -> {
                    ExperimentalPrefs.logging(this, !logging);
                    Toast.makeText(this, R.string.ipa_experimental_restart, Toast.LENGTH_LONG).show();
                    render();
                });
        ui.row(g, getString(R.string.ipa_experimental_target),
                ExperimentalPrefs.target(this), v -> chooseDiagnosticApp());
        ui.row(g, getString(R.string.ipa_experimental_export),
                getString(R.string.ipa_experimental_export_detail), v -> shareLogs());
        ui.row(g, getString(R.string.ipa_experimental_clear),
                getString(R.string.ipa_experimental_clear_detail), v -> confirmClearDiagnostics());

        g = ui.card(body, getString(R.string.ipa_settings_about));
        versionRow(g);
        ui.row(g, getString(R.string.ipa_settings_upstream, getString(R.string.upstream_version)), UPSTREAM.substring("https://".length()),
                v -> UpdateCheck.open(this, UPSTREAM));
        ui.row(g, getString(R.string.settings_licenses), "GPL-3.0-or-later", v -> showLicenses());
        ui.text(body, getString(R.string.licenses_body), 13, ui.textSecondary, ui.dp(12));
        ui.text(body, getString(R.string.about_firmware), 13, ui.textSecondary, ui.dp(8));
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

    private void confirmResetExperiments() {
        new AlertDialog.Builder(this)
                .setTitle(R.string.ipa_experimental_reset)
                .setMessage(R.string.ipa_experimental_reset_confirm)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(android.R.string.ok, (d, w) -> {
                    ExperimentalPrefs.reset(this);
                    Toast.makeText(this, R.string.ipa_experimental_restart, Toast.LENGTH_LONG).show();
                    render();
                }).show();
    }

    /** IpaApps.list parses guest bundles; run it off the UI thread. */
    private void chooseDiagnosticApp() {
        Toast.makeText(this, R.string.ipa_experimental_loading, Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            java.util.List<IpaApps.App> apps = IpaApps.list(getApplicationContext());
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                if (apps.isEmpty()) {
                    Toast.makeText(this, R.string.ipa_experimental_no_apps, Toast.LENGTH_LONG).show();
                    return;
                }
                String[] names = new String[apps.size()];
                for (int i = 0; i < apps.size(); ++i)
                    names[i] = apps.get(i).name + " (" + apps.get(i).program + ")";
                ui.choose(getString(R.string.ipa_experimental_target), names, -1, which -> {
                    if (which < 0 || which >= apps.size()) return;
                    String program = apps.get(which).program;
                    if (program == null || program.isEmpty()) {
                        Toast.makeText(this, R.string.ipa_experimental_no_program, Toast.LENGTH_LONG).show();
                        return;
                    }
                    ExperimentalPrefs.target(this, program);
                    Toast.makeText(this, R.string.ipa_experimental_restart, Toast.LENGTH_LONG).show();
                    render();
                });
            });
        }, "ipa-app-list").start();
    }

    private void confirmClearDiagnostics() {
        new AlertDialog.Builder(this)
                .setTitle(R.string.ipa_experimental_clear)
                .setMessage(R.string.ipa_experimental_clear_confirm)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(android.R.string.ok, (d, w) -> {
                    if (!ExperimentalLogs.clear(Kernel.home(this))) {
                        Toast.makeText(this, R.string.ipa_experimental_stop_first, Toast.LENGTH_LONG).show();
                        return;
                    }
                    // LogShare keeps up to two shared ZIPs in cache/logs.
                    File[] archives = LogProvider.dir(this).listFiles();
                    if (archives != null) for (File archive : archives)
                        if (archive.getName().startsWith("idroid-logs-")
                                && archive.getName().endsWith(".zip")) archive.delete();
                    render();
                }).show();
    }

    /** Collects the logs' ZIP on a thread, then opens the share sheet. */
    private void shareLogs() {
        new AlertDialog.Builder(this)
                .setTitle(R.string.ipa_experimental_export)
                .setMessage(R.string.ipa_experimental_privacy)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(android.R.string.ok, (d, w) -> collectLogs())
                .show();
    }

    private void collectLogs() {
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
