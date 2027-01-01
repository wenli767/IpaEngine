// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.FileInputStream;
import java.io.IOException;
import java.util.Properties;

public final class StandaloneTest {
    public static void main(String[] args) throws Exception {
        Properties p = new Properties();
        try (FileInputStream in = new FileInputStream(args[0])) { p.load(in); }
        StandaloneUpdate u = new StandaloneUpdate(p);
        String pkg = StandaloneUpdate.ID, signer = StandaloneUpdate.CERT;
        assert u.newer(pkg, signer, u.code - 1);
        assert !u.newer(pkg, signer, u.code);
        assert !u.newer(pkg, signer, u.code + 1);
        assert !u.newer("dev.wenli767.ipaengine.experimental", signer, u.code - 1);
        assert !u.newer(pkg, "debug", u.code - 1);
        assert u.download().equals("https://github.com/wenli767/IpaEngine/releases/download/standalone-v"
                + u.version + "-" + u.code + "/IPAEngine-" + u.version + "-Standalone.apk");
        for (String key : new String[]{"version", "signer", "package", "code", "sha256"}) {
            Properties bad = new Properties(p);
            bad.setProperty(key, "../experimental");
            try {
                new StandaloneUpdate(bad);
                throw new AssertionError(key);
            } catch (IOException expected) { }
        }
        long[] target = {11,12,13,14,15,16,17,18};
        assert WriterIdentity.initial(target, 17, 18) == 0;
        assert WriterIdentity.initial(target, 20, 18) == 6;
        assert WriterIdentity.initial(target, 17, 22) == 7;
        assert WriterIdentity.recheck(target, target, false, true) == 8;
        assert WriterIdentity.recheck(target, target, true, false) == 9;
        assert WriterIdentity.recheck(target, null, true, true) == 10;
        for (int i = 0; i < 8; i++) {
            long[] current = target.clone();
            current[i]++;
            assert WriterIdentity.recheck(target, current, true, true) == (i == 5 ? 0 : 11);
        }
    }
}
