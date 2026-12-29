// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.content.SharedPreferences;
import java.util.UUID;

/** App-owned per-boot outcome record. Beginning a real guest boot replaces the old record.
 * Reattaching to an existing guest must never call begin. Explicit selections remain separate.
 * This checkpoint enrolls preload; native multi-process producers are not implemented yet.
 */
final class ExperimentState {
    private ExperimentState() {}
    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("experiment_outcomes_v1", Context.MODE_PRIVATE);
    }
    static synchronized void begin(Context c) {
        boolean on = LazyStore.preload(c);
        prefs(c).edit().clear().putString("boot", UUID.randomUUID().toString())
                .putBoolean("preload.applied", on)
                .putString("preload.outcome", on ? "Not exercised" : "Off").commit();
    }
    static synchronized String boot(Context c) {
        return prefs(c).getString("boot", "");
    }
    static synchronized boolean isCurrent(Context c, String id) {
        return !id.isEmpty() && id.equals(boot(c));
    }
    static synchronized boolean preloadApplied(Context c) {
        return prefs(c).getBoolean("preload.applied", false);
    }
    static synchronized void preloadOutcome(Context c, String id, String outcome) {
        if (!isCurrent(c, id) || !preloadApplied(c)) return;
        if (prefs(c).getString("preload.outcome", "").startsWith("Failed:")) return;
        prefs(c).edit().putString("preload.outcome", outcome).commit();
    }
    static synchronized String preloadSummary(Context c) {
        String selected = LazyStore.preload(c) ? "On" : "Off";
        if (boot(c).isEmpty()) return "Requested: " + selected + "; no boot observed";
        boolean applied = preloadApplied(c);
        return "Requested: " + selected + "; last boot: "
                + (applied ? "On" : "Off") + " — " + prefs(c).getString("preload.outcome", "Not exercised")
                + (applied != LazyStore.preload(c) ? "; restart iOS to apply" : "");
    }
}
