// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;

/** Last checked guest preparation result, independent of optional performance recording. */
final class GuestPrepOutcome {
    private GuestPrepOutcome() {}
    private static final String PREF = "guest_preparation_v0318";

    static void record(Context c, boolean success) {
        c.getSharedPreferences(PREF, Context.MODE_PRIVATE).edit()
                .putString("result", success ? "complete" : "failed").commit();
    }

    static boolean failed(Context c) {
        return "failed".equals(c.getSharedPreferences(PREF, Context.MODE_PRIVATE)
                .getString("result", ""));
    }

    static String summary(Context c) {
        return failed(c) ? "Guest preparation failed; iOS boot blocked. See fwprep-job.log."
                : c.getSharedPreferences(PREF, Context.MODE_PRIVATE).getString("result", "not checked");
    }
}
