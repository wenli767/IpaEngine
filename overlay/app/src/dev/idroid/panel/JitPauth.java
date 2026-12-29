// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;

/** Experimental, boot-scoped, opt-in instruction optimization. */
final class JitPauth {
    private JitPauth() {}
    static boolean fastConvert(Context c) {
        return c.getSharedPreferences("jit_pauth", Context.MODE_PRIVATE).getBoolean("fast_convert", false);
    }
    static void setFastConvert(Context c, boolean enabled) {
        c.getSharedPreferences("jit_pauth", Context.MODE_PRIVATE).edit().putBoolean("fast_convert", enabled).commit();
    }
    static boolean enabled(Context c) {
        return c.getSharedPreferences("jit_pauth", Context.MODE_PRIVATE).getBoolean("enabled", false);
    }
    static void setEnabled(Context c, boolean enabled) {
        c.getSharedPreferences("jit_pauth", Context.MODE_PRIVATE).edit().putBoolean("enabled", enabled).commit();
    }
}
