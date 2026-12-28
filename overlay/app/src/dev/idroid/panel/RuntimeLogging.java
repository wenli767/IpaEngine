// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import java.io.File;

/** Master preference for logs produced during an IpaEngine run. */
final class RuntimeLogging {
    static final File DISCARD = new File("/dev/null");
    static final String QUIET_ENV = "IPA_NO_LOGGING";

    private static final boolean NATIVE = loadPanel();

    private RuntimeLogging() {}

    private static boolean loadPanel() {
        try {
            System.loadLibrary("idroidpanel");
            return true;
        } catch (LinkageError e) {
            return false;
        }
    }

    private static native void setQuiet(boolean quiet);

    static void setProcessLogging(boolean enabled) {
        if (NATIVE) setQuiet(!enabled);
    }

    static boolean enabled(Context context) {
        return context.getSharedPreferences("runtime_logging", Context.MODE_PRIVATE)
                .getBoolean("enabled", true);
    }

    static void setEnabled(Context context, boolean enabled) {
        context.getSharedPreferences("runtime_logging", Context.MODE_PRIVATE)
                .edit().putBoolean("enabled", enabled).apply();
    }

    static File output(Context context, File file) {
        return enabled(context) ? file : DISCARD;
    }
}
