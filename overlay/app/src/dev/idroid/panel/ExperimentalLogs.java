// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Date;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * Opt-in ikernel output capture. Keep at most one 64 MiB active session and one
 * 64 MiB frozen session, preserving the earliest 16 MiB and latest 48 MiB.
 * The reader never stops draining when the disk budget is full.
 */
final class ExperimentalLogs {
    private static final String TAG = "IpaExperimental";
    private static final long HEAD = 16L << 20, TAIL = 48L << 20;
    private static final long MIN_FREE = 192L << 20;
    private static final long HOST_EVENT_CAP = 64L << 10;
    // Bounded queue: excessive input may drop old markers but cannot grow memory unbounded.
    private static final ThreadPoolExecutor HOST_EVENTS = new ThreadPoolExecutor(
            1, 1, 0L, TimeUnit.MILLISECONDS, new ArrayBlockingQueue<>(2048), task -> {
        Thread t = new Thread(task, "ipa-host-events");
        t.setDaemon(true);
        return t;
    }, new ThreadPoolExecutor.DiscardOldestPolicy());
    private static volatile boolean capturing;
    private static volatile long currentBytes;

    private ExperimentalLogs() { }

    private static File dir(File home) { return new File(home, "experimental-logs"); }
    private static File file(File home, String name) { return new File(dir(home), name); }

    /**
     * Monotonic clock is shared with the guest's T timeline (CLOCK_MONOTONIC).
     * Only discrete touch boundaries are saved, never coordinates or entered text.
     * Host forwarding is not proof of guest delivery or a Frenzy handler callback.
     */
    static void markHostTouch(File home, String phase, int bootGeneration) {
        if (!capturing) return;
        if (!("down".equals(phase) || "up".equals(phase) || "cancel".equals(phase))) return;
        long monoMs = System.nanoTime() / 1_000_000L;
        long wallMs = System.currentTimeMillis();
        String event = "wall_epoch_ms=" + wallMs + " monotonic_ms=" + monoMs
                + " boot=" + bootGeneration + " host_forward_attempt=touch-" + phase
                + " guest_receipt=unobserved app_handler=unobserved\n";
        HOST_EVENTS.execute(() -> appendHostEvent(home, event));
    }

    private static void appendHostEvent(File home, String record) {
        File target = file(home, "active.events");
        if (!target.getParentFile().isDirectory() || !file(home, "active.meta").exists()) return;
        try {
            byte[] data = record.getBytes(StandardCharsets.US_ASCII);
            if (target.length() + data.length > HOST_EVENT_CAP) {
                byte[] old = Files.readAllBytes(target.toPath());
                int from = Math.max(0, old.length - 32 * 1024);
                while (from > 0 && from < old.length && old[from - 1] != '\n') ++from;
                try (FileOutputStream out = new FileOutputStream(target, false)) {
                    out.write("earlier_host_events_rotated=true\n".getBytes(StandardCharsets.US_ASCII));
                    out.write(old, from, old.length - from);
                }
            }
            try (FileOutputStream out = new FileOutputStream(target, true)) {
                out.write(data);
            }
        } catch (IOException e) {
            Log.w(TAG, "Could not retain host event marker", e);
        }
    }

    private static void finishHostEvents() {
        try {
            Future<?> drained = HOST_EVENTS.submit(() -> {});
            drained.get(2, TimeUnit.SECONDS);
        } catch (Exception e) {
            Log.w(TAG, "Host event markers may be incomplete", e);
        }
    }

    static boolean isCapturing() { return capturing; }

    static boolean hasFrozen(File home) {
        return file(home, "frozen.meta").exists();
    }

    /** Called before launching ikernel. Failure falls back to ordinary logging. */
    static boolean prepare(File home, String target, String profile) {
        if (capturing || home.getUsableSpace() < MIN_FREE) return false;
        File folder = dir(home);
        if (!folder.isDirectory() && !folder.mkdirs()) return false;
        if (file(home, "active.meta").exists() && !hasFrozen(home))
            freeze(home);
        if (hasFrozen(home)) return false; // never erase a session before export/clear
        clearActive(home);
        currentBytes = 0;
        try {
            String metadata = "started=" + new Date() + "\n"
                    + "target=" + target + "\nprofile=" + profile + "\n"
                    + "headLimit=" + HEAD + "\ntailLimit=" + TAIL + "\n"
                    + "format=raw bytes, ordered rolling tail\n"
                    + "host_event_clock=System.nanoTime/CLOCK_MONOTONIC milliseconds; guest T records use CLOCK_MONOTONIC\n";
            Files.write(file(home, "active.meta").toPath(), metadata.getBytes(StandardCharsets.UTF_8));
            return true;
        } catch (IOException e) {
            Log.w(TAG, "Cannot prepare diagnostic capture", e);
            clearActive(home);
            return false;
        }
    }

    static void abandon(File home) { clearActive(home); }

    static void capture(File home, Process process) {
        capturing = true;
        Thread reader = new Thread(() -> {
            RandomAccessFile first = null, last = null;
            boolean writeFailed = false;
            long total = 0;
            try (InputStream in = process.getInputStream()) {
                try {
                    first = new RandomAccessFile(file(home, "active.head"), "rw");
                    last = new RandomAccessFile(file(home, "active.tail"), "rw");
                } catch (IOException e) {
                    writeFailed = true;
                    Log.w(TAG, "Cannot open bounded diagnostic files; draining output without saving", e);
                }
                byte[] buffer = new byte[16384];
                int n;
                while ((n = in.read(buffer)) != -1) {
                    if (n == 0) continue;
                    if (!writeFailed) {
                        try {
                            if (total < HEAD) first.write(buffer, 0, (int) Math.min(n, HEAD - total));
                            long pos = total % TAIL;
                            int firstPart = (int) Math.min((long) n, TAIL - pos);
                            last.seek(pos);
                            last.write(buffer, 0, firstPart);
                            if (firstPart < n) {
                                last.seek(0);
                                last.write(buffer, firstPart, n - firstPart);
                            }
                        } catch (IOException e) {
                            writeFailed = true;
                            Log.w(TAG, "Diagnostic storage failed; continuing to drain ikernel", e);
                        }
                    }
                    total += n;
                    currentBytes = total;
                }
            } catch (IOException e) {
                writeFailed = true;
                Log.w(TAG, "Diagnostic pipe closed", e);
            } finally {
                try { if (first != null) first.close(); } catch (IOException ignored) { }
                try { if (last != null) last.close(); } catch (IOException ignored) { }
                appendMeta(home, "\nfinished=" + new Date() + "\nbytes=" + total
                        + "\ntruncated=" + (total > HEAD + TAIL)
                        + "\nwriteFailed=" + writeFailed + "\n");
                finishHostEvents();
                freeze(home);
                capturing = false;
            }
        }, "ipa-ikernel-diagnostics");
        reader.setDaemon(true);
        reader.start();
    }

    private static void appendMeta(File home, String text) {
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(file(home, "active.meta"), true)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            Log.w(TAG, "Diagnostic metadata", e);
        }
    }

    /** Freezes a bounded snapshot, never deleting the previous frozen capture. */
    private static void freeze(File home) {
        if (hasFrozen(home)) return;
        for (String ext : new String[]{"head", "tail", "meta", "events"}) {
            File from = file(home, "active." + ext);
            if (from.isFile() && !from.renameTo(file(home, "frozen." + ext)))
                Log.w(TAG, "Cannot preserve diagnostic segment " + ext);
        }
    }

    private static void clearActive(File home) {
        for (String ext : new String[]{"head", "tail", "meta", "events"})
            file(home, "active." + ext).delete();
    }

    static boolean clear(File home) {
        if (capturing) return false; // stop iOS first
        finishHostEvents();
        clearActive(home);
        for (String ext : new String[]{"head", "tail", "meta", "events"})
            file(home, "frozen." + ext).delete();
        return true;
    }

    static String status(File home) {
        if (capturing) return "Capturing (" + (currentBytes >> 20) + " MiB observed, 64 MiB retained)";
        if (hasFrozen(home)) return "Not recording: saved session must be exported and cleared before restart";
        return "No saved capture";
    }

    /** Call within the existing LogShare.collect ZIP writer, not on the UI thread. */
    static void writeZip(ZipOutputStream out, File home) throws IOException {
        boolean frozen = hasFrozen(home);
        String prefix = frozen ? "frozen" : "active";
        File report = new File(home, "fwprep-experimental.txt");
        if (report.isFile()) zipFile(out, "experimental/fwprep-services.txt", report, 8192);
        File meta = file(home, prefix + ".meta");
        if (!meta.isFile()) return;
        finishHostEvents();
        zipFile(out, "experimental/session.txt", meta, 8192);
        File events = file(home, prefix + ".events");
        if (events.isFile()) zipFile(out, "experimental/host-touch-events.txt", events, HOST_EVENT_CAP);
        File head = file(home, prefix + ".head");
        if (head.isFile()) zipFile(out, "experimental/startup.log", head, HEAD);
        File tail = file(home, prefix + ".tail");
        if (tail.isFile()) {
            long total = frozen ? parseTotal(meta) : currentBytes;
            long length = Math.min(tail.length(), TAIL);
            long start = total > TAIL ? total % TAIL : 0;
            if (start >= length) start = 0;
            out.putNextEntry(new ZipEntry("experimental/recent.log"));
            try (RandomAccessFile in = new RandomAccessFile(tail, "r")) {
                streamRange(in, out, start, length - start);
                streamRange(in, out, 0, start);
            }
            out.closeEntry();
        }
        // Report categories/timing only; no raw endpoints, URLs, account data or
        // misleading inference that a scene event proves an in-app navigation.
        PostTapTimeline.writeZip(out, home, file(home, prefix + ".events"),
                file(home, prefix + ".tail"),
                frozen ? parseTotal(meta) : currentBytes, TAIL);
    }

    private static long parseTotal(File meta) {
        try {
            for (String line : new String(Files.readAllBytes(meta.toPath()), StandardCharsets.UTF_8).split("\\n"))
                if (line.startsWith("bytes=")) return Long.parseLong(line.substring(6));
        } catch (Exception ignored) { }
        return 0;
    }

    private static void zipFile(ZipOutputStream out, String name, File file, long cap) throws IOException {
        out.putNextEntry(new ZipEntry(name));
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            streamRange(in, out, 0, Math.min(file.length(), cap));
        }
        out.closeEntry();
    }

    private static void streamRange(RandomAccessFile in, ZipOutputStream out, long at, long size)
            throws IOException {
        in.seek(at);
        byte[] buf = new byte[16384];
        while (size > 0) {
            int n = in.read(buf, 0, (int) Math.min(size, buf.length));
            if (n < 0) break;
            out.write(buf, 0, n);
            size -= n;
        }
    }
}
