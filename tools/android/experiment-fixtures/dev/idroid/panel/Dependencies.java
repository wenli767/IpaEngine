package dev.idroid.panel;
import android.content.Context;
import java.io.File;
final class Kernel {
    static File home(Context c){return c.home;}
    static boolean started(){return false;}
    static boolean panelAnswers(Context c){return false;}
    static void stopFailedExperiment(Context c,String id){throw new AssertionError();}
}
final class Gpu {
    static final String HOST="libgpuhost.so";
    static boolean trialEnabled(Context c){return c.getSharedPreferences("ipa_gpu_trial",0).getBoolean("defer",false);}
    static void setTrialEnabled(Context c,boolean on){c.getSharedPreferences("ipa_gpu_trial",0).edit().putBoolean("defer",on).commit();}
}
final class LazyStore {
    static boolean preload(Context c){return c.getSharedPreferences("lazy_store",0).getBoolean("preload",false);}
}
final class PerformanceCapture {
    static final int INPUT_DROP=31;
    static void mark(int event,long source,long a,long b,long c) {}
    static boolean selected(Context c){return c.getSharedPreferences("performance_capture",0).getBoolean("enabled",false);}
    static boolean effective(){return false;}
}
final class UpdateCheck { static String currentVersion(Context c){return "0.3.18";} }
