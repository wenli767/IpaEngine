// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Handler;
import android.os.Looper;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** In-app updates exclusively for the separately signed IPAEngine 0.14 Lab line. */
final class LabUpdates {
    static final String PACKAGE = "dev.wenli767.ipaengine.idroid14";
    static final String PREFIX = "ipaengine-idroid14-v";
    static final String REPO = "wenli767/IpaEngine";
    static final String SHA256 = "ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb";
    static final String PAGE = "https://github.com/" + REPO + "/releases";
    private static final Pattern CODE = Pattern.compile("(?m)^- Android versionCode: (\\d+)\\s*$");
    private static final Pattern COMMIT = Pattern.compile("(?m)^- Source commit: ([0-9a-f]{40})\\s*$");
    private static final Pattern VERSION = Pattern.compile("(?m)^- Version: (0\\.14\\.[0-9]+-test\\.[0-9a-f]{7,40})\\s*$");
    private static final Pattern TAG = Pattern.compile("^ipaengine-idroid14-v0\\.14\\.[0-9]+-test\\.([0-9a-f]{7,40})-r[0-9]+$");

    private LabUpdates() {}

    static void check(Context c, UpdateCheck.Result callback) {
        Context app = c.getApplicationContext();
        Handler main = new Handler(Looper.getMainLooper());
        new Thread(() -> {
            UpdateCheck.Release found = null;
            String error = null;
            try {
                long installed = app.getPackageManager()
                        .getPackageInfo(app.getPackageName(), 0).getLongVersionCode();
                found = discover(fetch(), installed);
            } catch (Exception e) {
                error = e.getMessage() == null ? "Lab releases cannot be checked" : e.getMessage();
            }
            UpdateCheck.Release candidate = found;
            String failure = error;
            main.post(() -> callback.done(candidate, failure));
        }, "lab-update-check").start();
    }

    static UpdateCheck.Release discover(JSONArray releases, long installedCode) {
        UpdateCheck.Release best = null;
        long bestCode = installedCode;
        for (int i = 0; i < releases.length(); ++i) {
            JSONObject release = releases.optJSONObject(i);
            if (release == null || release.optBoolean("draft", true) ||
                    !release.optBoolean("prerelease", false)) continue;
            String tag = release.optString("tag_name", "");
            Matcher tm = TAG.matcher(tag);
            if (!tm.matches()) continue;
            String body = release.optString("body", "");
            Matcher cm = COMMIT.matcher(body), vm = VERSION.matcher(body), code = CODE.matcher(body);
            if (!cm.find() || !vm.find() || !code.find() ||
                    !body.contains("- APK package: " + PACKAGE + " ") ||
                    !body.contains("- Signer SHA-256: " + SHA256)) continue;
            String commit = cm.group(1);
            if (!commit.startsWith(tm.group(1)) || !vm.group(1).endsWith(commit.substring(0, 7))) continue;
            long versionCode;
            try { versionCode = Long.parseLong(code.group(1)); }
            catch (NumberFormatException e) { continue; }
            if (versionCode <= bestCode) continue;
            JSONArray assets = release.optJSONArray("assets");
            String assetName = "IpaEngine-TEST-" + commit.substring(0, 7) + ".apk";
            String download = null;
            for (int k = 0; assets != null && k < assets.length(); ++k) {
                JSONObject a = assets.optJSONObject(k);
                if (a == null || !assetName.equals(a.optString("name")) ||
                        a.optLong("size", 0) <= 0) continue;
                String url = a.optString("browser_download_url", "");
                if (url.equals("https://github.com/" + REPO + "/releases/download/" + tag + "/" + assetName)
                        && download == null) download = url;
                else download = null; // duplicate or wrong-origin candidate fails closed
            }
            if (download == null) continue;
            String page = release.optString("html_url", "");
            if (!page.equals("https://github.com/" + REPO + "/releases/tag/" + tag)) continue;
            best = new UpdateCheck.Release(vm.group(1), release.optString("name", tag),
                    UpdateCheck.notes(body, false), download, page, true);
            bestCode = versionCode;
        }
        return best;
    }

    private static JSONArray fetch() throws IOException {
        URL url = new URL("https://api.github.com/repos/" + REPO + "/releases?per_page=40");
        HttpURLConnection c = (HttpURLConnection) url.openConnection();
        c.setConnectTimeout(10_000);
        c.setReadTimeout(15_000);
        c.setRequestProperty("Accept", "application/vnd.github+json");
        c.setRequestProperty("User-Agent", "IPAEngine-14-Lab");
        try {
            if (c.getResponseCode() != 200) throw new IOException("GitHub Lab releases: HTTP " + c.getResponseCode());
            try (InputStream in = c.getInputStream()) {
                return new JSONArray(UpdateVersion.readBounded(in, UpdateVersion.MAX_RESPONSE_BYTES));
            } catch (org.json.JSONException e) {
                throw new IOException("Invalid GitHub Lab release list", e);
            }
        } finally {
            c.disconnect();
        }
    }
}
