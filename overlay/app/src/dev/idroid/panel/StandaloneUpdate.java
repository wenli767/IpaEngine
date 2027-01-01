// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.IOException;
import java.util.Properties;

/** Derive both destinations from the promoted package identity. */
final class StandaloneUpdate {
    static final String ID = "dev.wenli767.ipaengine.standalone019";
    static final String CERT = "ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb";
    final String version, tag, file, checksum;
    final int code;

    StandaloneUpdate(Properties p) throws IOException {
        version = p.getProperty("version", "");
        checksum = p.getProperty("sha256", "");
        String number = p.getProperty("code", "");
        if (!ID.equals(p.getProperty("package")) || !CERT.equals(p.getProperty("signer"))
                || !version.matches("[0-9]+(\\.[0-9]+){2,3}") || !number.matches("[1-9][0-9]{0,8}")
                || !checksum.matches("[a-f0-9]{64}"))
            throw new IOException("Unexpected standalone release metadata");
        code = Integer.parseInt(number);
        tag = "standalone-v" + version + "-" + code;
        file = "IPAEngine-" + version + "-Standalone.apk";
    }

    boolean newer(String pkg, String signer, int installedCode) {
        return ID.equals(pkg) && CERT.equals(signer) && installedCode > 0 && code > installedCode;
    }

    String download() {
        return UpdateSite.home() + "/releases/download/" + tag + "/" + file;
    }
}
