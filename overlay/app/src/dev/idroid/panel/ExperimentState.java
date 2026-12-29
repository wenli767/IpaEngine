// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.content.SharedPreferences;
import java.util.UUID;
import java.io.*;
import android.util.Log;

/** App-owned per-boot outcome record. Beginning a real guest boot replaces the old record.
 * Reattaching to an existing guest must never call begin. Explicit selections remain separate.
 * Native producers share a bounded per-boot file; rename replaces the inode on a new boot.
 */
final class ExperimentState {
    private ExperimentState() {}
    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("experiment_outcomes_v1", Context.MODE_PRIVATE);
    }
    static final String[] KEYS = {"gpu", "jit", "fast", "native", "pcm", "ipc-empty", "ipc-sender", "advice"};
    static final String[] ENV = {"IPA_GPU_DEFER", "IPA_JIT_PAUTH", "IPA_FAST_CONVERT", "IPA_JSCVT_NATIVE",
            "IPA_PCM_QOS_REPAIR", "IPA_IPC_EMPTY", "IPA_IPC_SENDER", "IPA_READAHEAD"};
    static final String[] LABELS = {"Deferred GPU block release", "JIT PAuth optimization", "Fast number conversion",
            "Native FJCVTZS replacement", "PCM writer QoS repair", "Empty IPC batch fast path",
            "IPC sender credential snapshot", "Bounded readahead"};
    static final String[] VERSIONS = {"v0.3.4", "v0.3.11–13", "v0.3.14", "v0.4.1", "v0.4.1", "v0.4.1", "v0.4.1", "v0.4.1"};
    static synchronized boolean migrate(Context c) {
        SharedPreferences controls=c.getSharedPreferences("experiment_controls",0);
        if (controls.getInt("schema",0)==1) return true;
        // No persisted build marker reliably identifies old automatic v0.4.1 behavior.
        // Preserve explicit settings; ambiguous automatic features remain off.
        if (!c.getSharedPreferences("keyboard_options",0).edit().putInt("mode",0).remove("trace").commit()) return false;
        if (!c.getSharedPreferences("runtime_logging",0).edit().remove("enabled").commit()) return false;
        return controls.edit().putInt("schema",1).putString("default_reason","No verified legacy build marker; unproven automatic optimizations default off").commit();
    }
    static boolean selected(Context c, int i) {
        switch (i) {
            case 0: return Gpu.trialEnabled(c);
            case 1: return JitPauth.enabled(c);
            case 2: return JitPauth.fastConvert(c);
            default: return c.getSharedPreferences("experiment_controls",0).getBoolean(KEYS[i],false);
        }
    }
    static void select(Context c, int i, boolean on) {
        switch (i) {
            case 0: Gpu.setTrialEnabled(c,on); break;
            case 1: JitPauth.setEnabled(c,on); break;
            case 2: JitPauth.setFastConvert(c,on); break;
            default: c.getSharedPreferences("experiment_controls",0).edit().putBoolean(KEYS[i],on).commit();
        }
    }
    static boolean applied(Context c,int i) { return prefs(c).getBoolean(KEYS[i]+".applied",false); }
    static File statusFile(Context c) {
        String path = prefs(c).getString("status.path", "");
        return path.isEmpty() ? new File(Kernel.home(c), "experiment-status.bin") : new File(path);
    }
    static boolean recorderApplied(Context c) {
        return prefs(c).getBoolean("recorder.applied", false);
    }
    static void startupFailure(Context c, String reason) {
        prefs(c).edit().putString("startup.failure", reason).commit();
    }
    static String failureSummary(Context c) {
        String startup = startupFailure(c);
        if (!startup.isEmpty()) return startup;
        for (int i=0;i<KEYS.length;i++) {
            long st = nativeStatus(c,i);
            if ((st & 4) != 0) return LABELS[i] + ": " + reason(st);
        }
        String preload = prefs(c).getString("preload.outcome", "");
        return preload.startsWith("Failed:") ? "Preload iOS files: " + preload : "";
    }
    static String startupFailure(Context c) {
        return prefs(c).getString("startup.failure", "");
    }
    static boolean pending(Context c) {
        if (boot(c).isEmpty()) return false;
        if (preloadApplied(c)!=LazyStore.preload(c)) return true;
        if (prefs(c).getBoolean("recorder.applied",false)!=PerformanceCapture.selected(c)) return true;
        for(int i=0;i<KEYS.length;i++) if(applied(c,i)!=selected(c,i)) return true;
        return false;
    }
    static synchronized boolean begin(Context c, boolean safe) {
        if (!migrate(c)) {
            startupFailure(c, "Cannot migrate experiment preferences");
            return false;
        }
        boolean on = LazyStore.preload(c);
        String id = UUID.randomUUID().toString();
        File old = statusFile(c);
        File file = new File(Kernel.home(c), "experiment-status-" + id + ".bin");
        SharedPreferences.Editor editor = prefs(c).edit().clear().putString("boot", id)
                .putString("status.path", file.getAbsolutePath()).putBoolean("safe.boot",safe)
                .putBoolean("preload.applied", on).putBoolean("recorder.applied",PerformanceCapture.selected(c))
                .putString("preload.outcome", on ? "Not exercised" : "Off");
        for (int i=0;i<KEYS.length;i++) editor.putBoolean(KEYS[i]+".applied",selected(c,i));
        try (RandomAccessFile out = new RandomAccessFile(file, "rw")) {
            // Allocate the actual 256 bytes before native mmap writers start.
            out.write(new byte[256]);
            out.getFD().sync();
        } catch(IOException e) {
            file.delete();
            editor.putString("startup.failure", "Cannot prepare experiment status").commit();
            startupFailure(c, "Cannot prepare experiment status");
            return false;
        }
        if (!editor.commit()) {
            file.delete();
            startupFailure(c, "Cannot persist boot experiment snapshot");
            return false;
        }
        // Each producer receives the immutable boot-specific path. A delayed exec
        // cannot open a newer boot's inode, even after this process is recreated.
        if (!old.equals(file)) old.delete();
        File[] stale = file.getParentFile().listFiles((dir, name) ->
                name.startsWith("experiment-status-") && name.endsWith(".bin"));
        if (stale != null) for (File f : stale) if (!f.equals(file)) f.delete();
        return true;
    }
    static boolean preflight(Context c, boolean safe) {
        File status = statusFile(c);
        if (!status.isFile() || status.length() != 256 || !status.canRead() || !status.canWrite()) {
            startupFailure(c,"Experiment outcome store unavailable");
            return false;
        }
        File libs = new File(c.getApplicationInfo().nativeLibraryDir);
        if (!new File(libs,"libikernel.so").isFile()) {
            startupFailure(c,"Required iOS kernel unavailable");
            return false;
        }
        if (!safe && applied(c,0) && !new File(libs,Gpu.HOST).isFile()) {
            startupFailure(c,"Deferred GPU resource release: GPU host unavailable");
            return false;
        }
        return true;
    }
    static void enroll(Context c, ProcessBuilder process) {
        process.environment().put("IPA_EXPERIMENT_STATUS",statusFile(c).getAbsolutePath());
        for(int i=0;i<KEYS.length;i++) process.environment().put(ENV[i],applied(c,i)?"1":"0");
    }
    static long[] nativeOutcome(Context c, int i) {
        long[] record = new long[4];
        try(RandomAccessFile file=new RandomAccessFile(statusFile(c),"r")) {
            if (file.length() == 64) { // existing v0.3.18 checkpoint
                file.seek(8L*i);
                record[0] = Long.reverseBytes(file.readLong());
            } else if (file.length() == 256) {
                file.seek(32L*i);
                for(int j=0;j<record.length;j++) record[j]=Long.reverseBytes(file.readLong());
            }
        } catch(IOException e) { /* missing record is not an observed activation */ }
        return record;
    }
    static long nativeStatus(Context c,int i) { return nativeOutcome(c,i)[0]; }
    static String reason(long status) {
        if ((status & (1L<<8))!=0) return "no reachable executable island";
        if ((status & (1L<<9))!=0) return "stub write rejected";
        if ((status & (1L<<10))!=0) return "site publication rejected";
        if ((status & (1L<<11))!=0) return "priority permission denied";
        if ((status & (1L<<12))!=0) return "priority host rejection";
        if ((status & (1L<<13))!=0) return "host advice rejected";
        if ((status & (1L<<14))!=0) return "JIT host protection rejected";
        return "native operation rejected";
    }
    static String featureSummary(Context c,int i) {
        if(boot(c).isEmpty()) return "No boot observed";
        long[] outcome = nativeOutcome(c,i);
        long st=outcome[0];
        String startup=prefs(c).getString("startup.failure","");
        if (!startup.isEmpty()) return "Boot blocked: "+startup;
        if (!applied(c,i)) return "Last boot: Off" + (selected(c,i) ? "; restart iOS to apply" : "");
        String result=(st&4)!=0?"Failed: "+reason(st):(st&2)!=0?"Activated":(st&1)!=0?"Attempted":(st&8)!=0?"Not eligible":"Not exercised";
        long attempted = outcome[1], activated = outcome[2], failed = outcome[3];
        return "Last boot: On — " + result
                + "; attempts " + attempted + ", activations " + activated + ", failures " + failed
                + (selected(c,i)!=applied(c,i)?"; restart iOS to apply":"");
    }
    static String summary(Context c) {
        StringBuilder b=new StringBuilder("Build: "+UpdateCheck.currentVersion(c)+"; Safe Boot: "+prefs(c).getBoolean("safe.boot",false)+"; iDroid pin: 4dd8a9ade0fcb81839612122e55c1730877cf5cc\nBoot: "+boot(c)+"\n"+preloadSummary(c)+"\n"+prefs(c).getString("startup.failure",""));
        b.append("\n").append(recorderSummary(c));
        for(int i=0;i<KEYS.length;i++) b.append("\n").append(LABELS[i]).append(": requested ").append(selected(c,i)).append("; ").append(featureSummary(c,i));
        return b.toString();
    }
    static String recorderSummary(Context c) {
        return "Performance recording: requested " + PerformanceCapture.selected(c)
                + "; last boot " + recorderApplied(c)
                + "; attached " + PerformanceCapture.effective()
                + (recorderApplied(c) != PerformanceCapture.selected(c) ? "; restart iOS to apply" : "");
    }
    private static String monitoredBoot = "";
    static synchronized void monitor(Context c) {
        Context app=c.getApplicationContext(); String id=boot(app);
        if (id.isEmpty() || id.equals(monitoredBoot)) return;
        monitoredBoot = id;
        new Thread(() -> {
            try {
                while(isCurrent(app,id) && (Kernel.started() || Kernel.panelAnswers(app))) {
                    String failure = failureSummary(app);
                    if (!failure.isEmpty()) {
                        Log.e("Experiments", failure + "; stopping iOS");
                        Kernel.stopFailedExperiment(app,id); return;
                    }
                    try { Thread.sleep(500); } catch(InterruptedException e) { return; }
                }
            } finally {
                synchronized (ExperimentState.class) {
                    if (id.equals(monitoredBoot)) monitoredBoot = "";
                }
            }
        },"experiment-outcomes").start();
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
