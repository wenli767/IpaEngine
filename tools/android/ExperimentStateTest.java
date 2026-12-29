// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;
import android.content.Context;
import java.io.*;
import java.nio.file.Files;
public final class ExperimentStateTest {
    static void check(boolean v,String message){if(!v)throw new AssertionError(message);}
    public static void main(String[] args)throws Exception {
        File home=Files.createTempDirectory("ipa-experiment-test").toFile();
        Context c=new Context(home);
        try {
            check(ExperimentState.migrate(c),"fresh migration");
            for(int i=0;i<ExperimentState.KEYS.length;i++)check(!ExperimentState.selected(c,i),"fresh off "+i);
            c.getSharedPreferences("keyboard_options",0).edit().putInt("mode",2).putBoolean("trace",true).commit();
            c.getSharedPreferences("runtime_logging",0).edit().putBoolean("enabled",false).commit();
            c.getSharedPreferences("experiment_controls",0).edit().putInt("schema",0).commit();
            for(int i=0;i<ExperimentState.KEYS.length;i++)ExperimentState.select(c,i,i%2==0);
            ((Context.Prefs)c.getSharedPreferences("runtime_logging",0)).failNext=true;
            check(!ExperimentState.migrate(c),"failed migration must block");
            check(ExperimentState.migrate(c),"interrupted migration is repeatable");
            check(c.getSharedPreferences("keyboard_options",0).getInt("mode",-1)==0,"standard mode");
            check(c.getSharedPreferences("runtime_logging",0).getBoolean("enabled",true),"legacy log suppression removed");
            for(int i=0;i<ExperimentState.KEYS.length;i++)check(ExperimentState.selected(c,i)==(i%2==0),"explicit selection retained "+i);
            c.getSharedPreferences("performance_capture",0).edit().putBoolean("enabled",true).commit();
            c.getSharedPreferences("lazy_store",0).edit().putBoolean("preload",true).commit();
            check(ExperimentState.begin(c,false),"first boot");
            String old=ExperimentState.boot(c); File first=ExperimentState.statusFile(c);
            check(!ExperimentState.preflight(c,false),"missing kernel blocks boot");
            check(new File(home,"libikernel.so").createNewFile(),"kernel fixture");
            check(!ExperimentState.preflight(c,false),"selected GPU requires host");
            check(ExperimentState.preflight(c,true),"pre-existing Safe Boot does not start GPU host");
            check(new File(home,"libgpuhost.so").createNewFile(),"host fixture");
            check(ExperimentState.begin(c,false),"retry after prerequisite fixed");
            old=ExperimentState.boot(c); first=ExperimentState.statusFile(c);
            check(ExperimentState.preflight(c,false),"valid preflight");
            check(ExperimentState.recorderApplied(c),"recorder applied on");
            for(int i=0;i<ExperimentState.KEYS.length;i++){
                check(ExperimentState.applied(c,i)==(i%2==0),"boot snapshot "+i);
                ExperimentState.select(c,i,i%2!=0);
            }
            c.getSharedPreferences("performance_capture",0).edit().putBoolean("enabled",false).commit();
            check(ExperimentState.pending(c)&&ExperimentState.recorderApplied(c),"pending selection cannot change active boot");
            check(ExperimentState.boot(c).equals(old),"preference changes do not replace boot");
            for(int i=0;i<ExperimentState.KEYS.length;i++){
                check(ExperimentState.applied(c,i)==(i%2==0),"ON/OFF remains frozen "+i);
                ProcessBuilder pb=new ProcessBuilder("true"); ExperimentState.enroll(c,pb);
                check(pb.environment().get(ExperimentState.ENV[i]).equals(i%2==0?"1":"0"),"native flag "+i);
                check(pb.environment().get("IPA_EXPERIMENT_STATUS").equals(first.getAbsolutePath()),"native boot identity");
            }
            try(RandomAccessFile f=new RandomAccessFile(first,"rw")){
                f.seek(32L*2); for(long v:new long[]{7|(1L<<9),4,3,1})f.writeLong(Long.reverseBytes(v));
            }
            check(ExperimentState.featureSummary(c,2).contains("Failed: stub write rejected"),"failure precedes activation");
            check(ExperimentState.summary(c).contains("activations 3, failures 1"),"counts exported recorder independent");
            ExperimentState.preloadOutcome(c,old,"Failed: fixture");
            ExperimentState.preloadOutcome(c,old,"Activated");
            check(ExperimentState.preloadSummary(c).contains("Failed"),"preload failure precedence");
            check(ExperimentState.begin(c,false),"new boot succeeds");
            check(!ExperimentState.boot(c).equals(old)&&!first.exists(),"stale pathname removed");
            ExperimentState.preloadOutcome(c,old,"Failed: stale");
            check(!ExperimentState.preloadSummary(c).contains("stale"),"stale outcome rejected");
            check(!ExperimentState.recorderApplied(c)&&!ExperimentState.pending(c),"new preferences now applied");
            for(int i=0;i<ExperimentState.KEYS.length;i++)check(ExperimentState.applied(c,i)==(i%2!=0),"opposite boot snapshot "+i);
            System.out.println("ExperimentStateTest: defaults, explicit migration, preflight, paired snapshots, failure precedence, stale boot and recorder-off export passed");
        } finally {
            for(File f:home.listFiles())f.delete(); home.delete();
        }
    }
}
