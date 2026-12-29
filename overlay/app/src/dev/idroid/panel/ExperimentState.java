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
    static File statusFile(Context c) { return new File(Kernel.home(c),"experiment-status.bin"); }
    static boolean pending(Context c) {
        if (boot(c).isEmpty()) return false;
        if (preloadApplied(c)!=LazyStore.preload(c)) return true;
        if (prefs(c).getBoolean("recorder.applied",false)!=PerformanceCapture.selected(c)) return true;
        for(int i=0;i<KEYS.length;i++) if(applied(c,i)!=selected(c,i)) return true;
        return false;
    }
    static synchronized boolean begin(Context c) {
        if (!migrate(c)) return false;
        boolean on = LazyStore.preload(c);
        SharedPreferences.Editor editor = prefs(c).edit().clear().putString("boot", UUID.randomUUID().toString())
                .putBoolean("preload.applied", on).putBoolean("recorder.applied",PerformanceCapture.selected(c))
                .putString("preload.outcome", on ? "Not exercised" : "Off");
        for (int i=0;i<KEYS.length;i++) editor.putBoolean(KEYS[i]+".applied",selected(c,i));
        if (!editor.commit()) return false;
        File file=statusFile(c), tmp=new File(file.getPath()+".new");
        try (RandomAccessFile out=new RandomAccessFile(tmp,"rw")) {
            out.setLength(0); out.setLength(64); out.getFD().sync();
            if(!tmp.renameTo(file)) throw new IOException("status publication");
            return true;
        } catch(IOException e) { Log.e("Experiments","Cannot prepare status",e); prefs(c).edit().putString("startup.failure","Cannot prepare experiment status").commit(); return false; }
    }
    static void enroll(Context c, ProcessBuilder process) {
        process.environment().put("IPA_EXPERIMENT_STATUS",statusFile(c).getAbsolutePath());
        for(int i=0;i<KEYS.length;i++) process.environment().put(ENV[i],applied(c,i)?"1":"0");
    }
    static long nativeStatus(Context c,int i) {
        try(RandomAccessFile file=new RandomAccessFile(statusFile(c),"r")) {
            file.seek(8L*i); return Long.reverseBytes(file.readLong());
        } catch(IOException e) { return 0; }
    }
    static String reason(long status) {
        if ((status & (1L<<8))!=0) return "no reachable executable island";
        if ((status & (1L<<9))!=0) return "stub write rejected";
        if ((status & (1L<<10))!=0) return "site publication rejected";
        if ((status & (1L<<11))!=0) return "priority permission denied";
        if ((status & (1L<<12))!=0) return "priority host rejection";
        if ((status & (1L<<13))!=0) return "host advice rejected";
        return "native operation rejected";
    }
    static String featureSummary(Context c,int i) {
        if(boot(c).isEmpty()) return "No boot observed";
        long st=nativeStatus(c,i);
        String startup=prefs(c).getString("startup.failure","");
        if (!startup.isEmpty()) return "Boot blocked: "+startup;
        String result=!applied(c,i)?"Off":(st&4)!=0?"Failed: "+reason(st):(st&2)!=0?"Activated":(st&1)!=0?"Attempted":(st&8)!=0?"Not eligible":"Not exercised";
        return "Last boot: "+result+(selected(c,i)!=applied(c,i)?"; restart iOS to apply":"");
    }
    static void recorderStarted(Context c, long token) {
        if (token > 0 && !boot(c).isEmpty())
            prefs(c).edit().putLong("recorder.token", token).commit();
    }
    private static String sourceRevision(Context c) {
        try (BufferedReader input = new BufferedReader(new InputStreamReader(
                c.getAssets().open("ipa-source-revision.txt"), java.nio.charset.StandardCharsets.US_ASCII))) {
            String sha = input.readLine();
            return sha != null && sha.matches("[0-9a-f]{40}") ? sha : "unknown";
        } catch (IOException e) { return "unknown"; }
    }
    static String summary(Context c) {
        StringBuilder b=new StringBuilder("Build: "+UpdateCheck.currentVersion(c)+"; iDroid pin: 4dd8a9ade0fcb81839612122e55c1730877cf5cc\nSource revision: "+sourceRevision(c)
                +"\nBoot: "+boot(c)+"\nRecorder boot: "+prefs(c).getLong("recorder.token",0)
                +"\nRecorder applied: "+prefs(c).getBoolean("recorder.applied",false)
                +"\n"+preloadSummary(c)+"\n"+prefs(c).getString("startup.failure",""));
        for(int i=0;i<KEYS.length;i++) b.append("\n").append(LABELS[i]).append(": requested ").append(selected(c,i)).append("; ").append(featureSummary(c,i));
        return b.toString();
    }
    static void monitor(Context c) {
        Context app=c.getApplicationContext(); String id=boot(app);
        new Thread(() -> {
            while(isCurrent(app,id) && (Kernel.started() || Kernel.panelAnswers(app))) {
                for(int i=0;i<KEYS.length;i++) if((nativeStatus(app,i)&4)!=0) {
                    Log.e("Experiments",LABELS[i]+": native operation failed; stopping iOS");
                    Kernel.stopFailedExperiment(app,id); return;
                }
                if (prefs(app).getString("preload.outcome","").startsWith("Failed:")) { Kernel.stopFailedExperiment(app,id); return; }
                try { Thread.sleep(500); } catch(InterruptedException e) { return; }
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
