// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.widget.TextView;
import android.content.pm.PackageInfo;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Locale;
import java.util.Properties;

/** Startup and Settings both read the same promoted standalone channel. */
final class UpdateCheck {
    static final String REPO = UpdateSite.REPO;
    static final String BETA_TAG = UpdateSite.BETA_TAG;
    private static final String PREFS = "update", SKIPPED = "skipped", LATER = "later-version", LATER_UNTIL = "later-until",
            BETA = "beta";
    private static final long LATER_FOR = 24 * 3600 * 1000L;
    private static boolean launched;  // one check a process (a start of the app)
    // A start's offer not answered yet, and the activity to show it on: an activity made anew
    // (a configuration change at the start) loses its dialog, and the new one shows it again.
    private static Release pending;
    private static java.lang.ref.WeakReference<Activity> showOn = new java.lang.ref.WeakReference<>(null);

    static final class Release {
        final String version, name, notes, download, page;
        final boolean beta;

        Release(String version, String name, String notes, String download, String page, boolean beta) {
            this.version = version;
            this.name = name;
            this.notes = notes;
            this.download = download;
            this.page = page;
            this.beta = beta;
        }
    }

    interface Result {
        /** On the main thread: the newer release, null if this is the latest, or failed with the reason. */
        void done(Release newer, String error);
    }

    private UpdateCheck() {}

    /** At a start of the app (an activity's onCreate): a newer release the user has not put off is offered. */
    static void onLaunch(Activity a) {
        showOn = new java.lang.ref.WeakReference<>(a);
        if (launched) {
            showPending();
            return;
        }
        launched = true;
        final Context app = a.getApplicationContext();
        check(app, (newer, error) -> {
            if (newer == null) return;
            SharedPreferences p = prefs(app);
            if (newer.version.equals(p.getString(SKIPPED, null))) return;
            // "Later" puts off that version, and a beta build any beta build: there is a new one at every change.
            boolean putOff = newer.beta || newer.version.equals(p.getString(LATER, null));
            if (putOff && System.currentTimeMillis() < p.getLong(LATER_UNTIL, 0)) return;
            pending = newer;
            showPending();
        });
    }

    private static void showPending() {
        Activity a = showOn.get();
        if (pending == null || a == null || a.isFinishing() || a.isDestroyed()) return;
        offer(a, pending, true);
    }

    /** Whether beta builds are offered as well as releases (the settings' switch). */
    static boolean beta(Context c) {
        return prefs(c).getBoolean(BETA, false);
    }

    static void setBeta(Context c, boolean on) {
        prefs(c).edit().putBoolean(BETA, on).apply();
    }

    /** Asks GitHub on a thread of its own; the answer comes on the main thread. */
    static void check(Context c, Result result) {
        Handler main = new Handler(Looper.getMainLooper());
        new Thread(() -> {
            try {
                Release newer = standalone(c);
                main.post(() -> result.done(newer, null));
            } catch (Exception e) {
                String error = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
                main.post(() -> result.done(null, error));
            }
        }, "update-check").start();
    }

    @SuppressWarnings("deprecation")
    private static Release standalone(Context c) throws Exception {
        String pkg = c.getPackageName();
        if (!StandaloneUpdate.ID.equals(pkg)) return null;
        PackageInfo info = c.getPackageManager().getPackageInfo(pkg, PackageManager.GET_SIGNATURES);
        if (info.signatures == null || info.signatures.length != 1) return null;
        byte[] digest = MessageDigest.getInstance("SHA-256").digest(info.signatures[0].toByteArray());
        StringBuilder signer = new StringBuilder();
        for (byte b : digest) signer.append(String.format(Locale.ROOT, "%02x", b & 255));
        if (!StandaloneUpdate.CERT.equals(signer.toString())) return null;
        HttpURLConnection h = (HttpURLConnection) new URL("https://raw.githubusercontent.com/"
                + REPO + "/main/channels/standalone019.properties").openConnection();
        h.setConnectTimeout(10000);
        h.setReadTimeout(15000);
        h.setUseCaches(false);
        h.setInstanceFollowRedirects(false);
        Properties metadata = new Properties();
        try {
            int status = h.getResponseCode();
            if (status != 200) throw new IOException("HTTP " + status);
            try (InputStream in = h.getInputStream()) { metadata.load(in); }
        } finally {
            h.disconnect();
        }
        StandaloneUpdate release = new StandaloneUpdate(metadata);
        if (!release.newer(pkg, signer.toString(), info.versionCode)) return null;
        String label = release.version + " (" + release.code + ")";
        return new Release(label, "IPAEngine " + label,
                "Standalone testing APK\nSHA-256 " + release.checksum,
                release.download(), UpdateSite.page(release.tag), false);
    }
    /**
     * The dialog that offers a newer release; with "skip this version" at a start's (a beta
     * build's has the release page instead: skipped, the next change's would be offered).
     */
    static void offer(Activity a, Release r, boolean atLaunch) {
        TextView notes = new TextView(a);
        notes.setText(r.notes.isEmpty() ? a.getString(R.string.update_no_notes) : r.notes);
        notes.setTextSize(14);
        notes.setTextColor(a.getColor(R.color.dialog_message));
        notes.setLineSpacing(0f, 1.4f);
        notes.setTextIsSelectable(true);
        int pad = (int) (24 * a.getResources().getDisplayMetrics().density);
        notes.setPadding(pad, pad / 3, pad, 0);
        Dialogs.Builder b = Dialogs.builder(a)
                .setTitle(a.getString(r.beta ? R.string.update_title_beta : R.string.update_title, r.version, currentVersion(a)))
                .setView(notes);
        if (atLaunch) {
            // Answered (a button, or back): not shown again in this process.
            b.setPositiveButton(R.string.update_download, (d, w) -> {
                pending = null;
                open(a, r.download);
            });
            b.setOnCancelListener(d -> pending = null);
            b.setNegativeButton(R.string.update_later, (d, w) -> {
                pending = null;
                prefs(a).edit().putString(LATER, r.version).putLong(LATER_UNTIL, System.currentTimeMillis() + LATER_FOR).apply();
            });
            if (r.beta) {
                b.setNeutralButton(R.string.update_page, (d, w) -> {
                    pending = null;
                    open(a, r.page);
                });
            } else {
                b.setNeutralButton(R.string.update_skip, (d, w) -> {
                    pending = null;
                    prefs(a).edit().putString(SKIPPED, r.version).apply();
                });
            }
        } else {
            b.setPositiveButton(R.string.update_download, (d, w) -> open(a, r.download));
            b.setNegativeButton(R.string.update_later, null);
            b.setNeutralButton(R.string.update_page, (d, w) -> open(a, r.page));
        }
        b.show();
    }

    static String currentVersion(Context c) {
        try {
            String v = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
            return v != null ? v : "0";
        } catch (PackageManager.NameNotFoundException e) {
            return "0";
        }
    }

    static void open(Context c, String url) {
        try {
            c.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (RuntimeException e) {
            android.widget.Toast.makeText(c, url, android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    /**
     * The release notes, in this language and as plain text. The project's notes are English,
     * then a line "---", then Chinese; the Markdown is taken out (headings, emphasis, links,
     * quotes, GitHub's [!NOTE] marks), lists become bullets.
     */
    static String notes(String body, boolean chinese) {
        body = body.replace("\r\n", "\n");
        String[] halves = body.split("\n---+\n");
        String part = halves[0];
        if (halves.length > 1) {
            for (String h : halves) {
                if (hasHan(h) == chinese) { part = h; break; }
            }
        }
        StringBuilder out = new StringBuilder();
        for (String line : part.split("\n")) {
            String l = line.trim();
            if (l.matches(">?\\s*\\[![A-Z]+\\]")) continue;
            l = l.replaceFirst("^>\\s?", "")
                    .replaceFirst("^#{1,6}\\s+", "")
                    .replaceFirst("^[-*]\\s+", "• ")
                    .replaceAll("\\[([^\\]]+)\\]\\([^)]+\\)", "$1")
                    .replace("**", "")
                    .replace("`", "");
            if (l.isEmpty() && (out.length() == 0 || out.toString().endsWith("\n\n"))) continue;
            out.append(l).append('\n');
        }
        return out.toString().trim();
    }

    private static boolean hasHan(String s) {
        for (int i = 0; i < s.length(); i++)
            if (Character.UnicodeScript.of(s.charAt(i)) == Character.UnicodeScript.HAN) return true;
        return false;
    }

    /**
     * Versions compared by their numbers: "0.10" after "0.9", "1.0" the same as "1". With the
     * same numbers, a test version ("0.3.0-rc1") is before its final release ("0.3.0"). Nothing
     * else after a "-" is compared: a build after a tag ("0.2.0-3-gabc1234") is that tag's
     * version, so the next release is offered to it and the same one is not.
     */
    static int compare(String a, String b) {
        String[] x = release(a).split("[^0-9]+"), y = release(b).split("[^0-9]+");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            long p = i < x.length && !x[i].isEmpty() ? Long.parseLong(x[i]) : 0;
            long q = i < y.length && !y[i].isEmpty() ? Long.parseLong(y[i]) : 0;
            if (p != q) return p < q ? -1 : 1;
        }
        return Boolean.compare(isTest(b), isTest(a));
    }

    /** Whether it is a test version, or a build after one: a word follows the numbers ("0.3.0-rc1", "0.3.0-rc1-2-gabc1234"). */
    private static boolean isTest(String version) {
        String rest = version.substring(release(version).length());
        return rest.matches("-[A-Za-z].*") && !rest.equals("-dirty");  // "-dirty": built with changes not committed
    }

    private static String release(String version) {
        int dash = version.indexOf('-');
        return dash < 0 ? version : version.substring(0, dash);
    }

    /**
     * Builds in the order they were made: by the release they follow, then by the commits
     * since it ("0.3-2-gabc1234" after "0.3-1-gdef5678", which is after "0.3"). On main's
     * history, the order of their version codes (the number of commits), which Android
     * installs by.
     */
    static int compareBuild(String a, String b) {
        int c = compare(a, b);
        return c != 0 ? c : Long.compare(commitsAfter(a), commitsAfter(b));
    }

    private static long commitsAfter(String version) {
        String[] parts = version.split("-");
        return parts.length > 1 && parts[1].matches("[0-9]{1,18}") ? Long.parseLong(parts[1]) : 0;
    }
}
