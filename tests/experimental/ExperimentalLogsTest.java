// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/** Runs on the host JVM without an Android device; exercises the actual trace writer. */
public final class ExperimentalLogsTest {
    public static void main(String[] args) throws Exception {
        File home = Files.createTempDirectory("experimental-trace-test").toFile();
        if (!ExperimentalLogs.prepare(home, "AppProduction", "notifications"))
            throw new AssertionError("could not initialize capture");

        // >100 MiB of output with markers at opposite ends, not just a tiny ZIP-tail test.
        Process p = new ProcessBuilder("sh", "-c",
                "printf START_MARKER; head -c 125829120 /dev/zero; printf END_MARKER").start();
        ExperimentalLogs.capture(home, p);
        if (p.waitFor() != 0) throw new AssertionError("producer failed");
        for (int i = 0; i < 200 && !ExperimentalLogs.hasFrozen(home); i++)
            Thread.sleep(50);
        if (!ExperimentalLogs.hasFrozen(home)) throw new AssertionError("session did not freeze");
        File dir = new File(home, "experimental-logs");
        File head = new File(dir, "frozen.head");
        File tail = new File(dir, "frozen.tail");
        if (head.length() != 16L << 20 || tail.length() != 48L << 20)
            throw new AssertionError("wrong bounded retention " + head.length() + " " + tail.length());
        if (new File(dir, "active.head").exists()) throw new AssertionError("active session leaked");

        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(bytes)) {
            ExperimentalLogs.writeZip(zip, home);
        }
        boolean start = false, end = false, truncated = false;
        try (ZipInputStream zip = new ZipInputStream(new ByteArrayInputStream(bytes.toByteArray()))) {
            ZipEntry e;
            while ((e = zip.getNextEntry()) != null) {
                byte[] data = zip.readAllBytes();
                if (e.getName().equals("experimental/startup.log")) {
                    start = new String(data, 0, Math.min(64, data.length), StandardCharsets.UTF_8)
                            .contains("START_MARKER");
                } else if (e.getName().equals("experimental/recent.log")) {
                    end = new String(data, Math.max(0, data.length - 128),
                            Math.min(128, data.length), StandardCharsets.UTF_8)
                            .contains("END_MARKER");
                } else if (e.getName().equals("experimental/session.txt")) {
                    truncated = new String(data, StandardCharsets.UTF_8).contains("truncated=true");
                }
                zip.closeEntry();
            }
        }
        if (!start || !end || !truncated)
            throw new AssertionError("missing startup, tail or truncation evidence: " + start + " " + end + " " + truncated);
        if (!ExperimentalLogs.clear(home) || ExperimentalLogs.hasFrozen(home))
            throw new AssertionError("clear did not remove saved session");
        System.out.println("Bounded experimental diagnostics: PASS (>120 MiB, startup+tail, ZIP, clear)");
    }
}
