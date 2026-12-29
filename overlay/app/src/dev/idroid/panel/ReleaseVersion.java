// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.IOException;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Fork release manifest line, emitted only after CI checks the exact signed APK. */
final class ReleaseVersion {
    private ReleaseVersion() {}
    private static final Pattern LINE = Pattern.compile(
            "^IPAEngine-Release: versionCode=([1-9][0-9]{0,9}) asset=([A-Za-z0-9._-]+\\.apk) sha256=([a-f0-9]{64})$");

    static String assetName(String tag) { return "IpaEngine-" + tag.replace('/', '-') + ".apk"; }

    static long read(String notes, String expectedAsset) throws IOException {
        long result = -1;
        for (String line : notes.split("\\R")) {
            if (!line.trim().startsWith("IPAEngine-Release:")) continue;
            Matcher m = LINE.matcher(line.trim());
            if (result >= 0 || !m.matches() || !expectedAsset.equals(m.group(2)))
                throw new IOException("invalid release versionCode metadata");
            result = Long.parseLong(m.group(1));
            if (result > 2100000000L) throw new IOException("invalid Android versionCode");
        }
        if (result < 0) throw new IOException("verified release versionCode metadata missing");
        return result;
    }

    static boolean isNewer(long release, long installed) throws IOException {
        if (release <= 0 || installed <= 0) throw new IOException("versionCode unavailable");
        return release > installed;
    }
}
