// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.File;
import java.io.IOException;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;

/** The actual 0.3.18 ported GuestFiles.daemonJobs method, with host-only Android stubs. */
public final class GuestJobTest {
    private static final Method RUN;
    static {
        try {
            RUN = GuestFiles.class.getDeclaredMethod("daemonJobs",
                    Context.class, File.class, boolean.class, String.class);
            RUN.setAccessible(true);
        } catch (NoSuchMethodException error) {
            throw new ExceptionInInitializerError(error);
        }
    }

    private static void check(boolean b, String reason) {
        if (!b) throw new AssertionError(reason);
    }

    private static void call(Context c, Path root, boolean packages) throws Exception {
        try {
            RUN.invoke(null, c, root.toFile(), packages, "yes");
        } catch (InvocationTargetException e) {
            if (e.getCause() instanceof IOException) throw (IOException) e.getCause();
            if (e.getCause() instanceof RuntimeException) throw (RuntimeException) e.getCause();
            throw new AssertionError(e.getCause());
        }
    }

    private static void bad(Context c, Path root, String message) throws Exception {
        try { call(c, root, false); } catch (IOException e) {
            check(e.getMessage().contains(message), "wrong checked boot error " + e);
            return;
        }
        throw new AssertionError("GuestFiles silently accepted " + message);
    }

    private static void shell(Path script, String body) throws Exception {
        Files.write(script, ("#!/bin/sh\n" + body + "\n").getBytes(StandardCharsets.UTF_8));
        check(script.toFile().setExecutable(true), "cannot execute fake fwprep");
    }

    public static void main(String[] args) throws Exception {
        Path home = Files.createTempDirectory("ipa-v18-jobs-");
        Path root = home.resolve("root");
        Path xpc = root.resolve("System/Library/xpc");
        Files.createDirectories(xpc);
        Files.write(xpc.resolve("launchd.plist"), new byte[]{55, 44});
        Path save = root.resolve("private/var/mobile/Containers/Data/Application/Frenzy/save");
        Files.createDirectories(save.getParent());
        byte[] saved = {22, 12, 3, 6};
        Files.write(save, saved);
        Path bin = home.resolve("libfwprep.so");
        Context c = new Context();
        c.info.nativeLibraryDir = home.toString();
        shell(bin, "printf '%s\\n' \"$*\"; exit 0");
        call(c, root, true);
        String log = new String(Files.readAllBytes(home.resolve("fwprep-job.log")), StandardCharsets.UTF_8);
        check(log.contains("job -root") && log.contains("-packages")
                && log.contains("-island-fill yes"), "fwprep launch options changed");
        check(Arrays.equals(Files.readAllBytes(save), saved), "guest save changed on success");

        shell(bin, "echo 'fwprep error'; exit 7");
        bad(c, root, "exit 7");
        check(new String(Files.readAllBytes(home.resolve("fwprep-job.log")),
                StandardCharsets.UTF_8).contains("fwprep error"), "missing helpful error log");

        Files.delete(bin);
        bad(c, root, "executable missing");
        check(Arrays.equals(Files.readAllBytes(save), saved), "guest save changed after failure");

        // Check the actual thread-interruption branch; do not wait 30 seconds.
        shell(bin, "exec sleep 5");
        java.util.concurrent.atomic.AtomicReference<Throwable> outcome =
                new java.util.concurrent.atomic.AtomicReference<>();
        Thread worker = new Thread(() -> {
            try { call(c, root, false); }
            catch (Throwable e) { outcome.set(e); }
        });
        worker.start();
        Thread.sleep(150);
        worker.interrupt();
        worker.join(4000);
        check(!worker.isAlive(), "interrupted helper did not terminate");
        check(outcome.get() instanceof IOException &&
              outcome.get().getMessage().contains("interrupted"),
              "interrupted guest job should block boot");
        check(Arrays.equals(Files.readAllBytes(save), saved), "guest save changed on interrupt");
        System.out.println("Checked v0.3.18 job: success, failure, missing binary, interrupt and root preserved");
    }
}
