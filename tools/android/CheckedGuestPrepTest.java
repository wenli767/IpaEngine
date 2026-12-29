// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;
import java.io.*;
import java.nio.file.Files;
import java.util.Arrays;
public final class CheckedGuestPrepTest {
    interface Task { void run() throws IOException; }
    static void reject(Task task,String expected)throws Exception {
        try { task.run(); throw new AssertionError("accepted: "+expected); }
        catch(IOException e){if(!e.getMessage().contains(expected))throw e;}
    }
    public static void main(String[] args)throws Exception{
        File dir=Files.createTempDirectory("ipa-checkprep").toFile();
        File log=new File(dir,"fwprep-job.log");
        try{
            CheckedGuestPrep.run(Arrays.asList("sh","-c","echo prepared"),log,2,1);
            if(!new String(Files.readAllBytes(log.toPath()),"UTF-8").contains("prepared"))throw new AssertionError("log");
            reject(()->CheckedGuestPrep.run(Arrays.asList(new File(dir,"missing").getPath()),log,2,1),"Cannot run program");
            reject(()->CheckedGuestPrep.run(Arrays.asList("sh","-c","exit 7"),log,2,1),"exit 7");
            reject(()->CheckedGuestPrep.run(Arrays.asList("sleep","60"),log,1,2),"timed out");
            Thread.currentThread().interrupt();
            reject(()->CheckedGuestPrep.run(Arrays.asList("sleep","60"),log,5,2),"interrupted");
            if(!Thread.interrupted())throw new AssertionError("interrupt not restored");
            System.out.println("CheckedGuestPrepTest: success, missing executable, nonzero exit, timeout and interruption passed");
        }finally{log.delete();dir.delete();}
    }
}
