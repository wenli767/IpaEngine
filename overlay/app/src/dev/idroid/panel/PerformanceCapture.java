// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.os.Build;
import android.os.PowerManager;
import android.os.SystemClock;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** Opt-in boot-scoped performance recorder. Numeric records contain no guest content. */
final class PerformanceCapture {
    private static final String PREF = "performance_capture";
    private static final String CURRENT = "current.bin", STAGING = "staging.bin";
    private static final int HEADER = 8192, RECORD = 64;
    private static final int[] SLOTS_V1 = {512, 16384, 32768, 32768, 16384, 2048};
    private static final int[] SLOTS = {4096, 65536, 131072, 131072, 65536, 32768, 16384, 65536};
    private static final long SIZE_V1 = HEADER + 100864L * RECORD;
    private static final long SIZE = HEADER + 512000L * RECORD;
    private static final long MAGIC_V1 = 0x4950415045524631L;
    private static final long MAGIC_V2 = 0x4950415045524632L;
    private static final long MAGIC = 0x4950415045524633L;
    private static final boolean NATIVE = load();
    private static volatile long boot;
    private static File file;
    private static Context recorderApp;
    private static Thread sampler;

    static final int BOOT = 1, REATTACH = 2, STOP = 3, FAILURE = 4, PREPARE = 5, LAUNCH = 6,
            CACHE = 7, GPU_ATTEMPT = 8, APP_OPEN = 9, BOARD_READY = 10, BOOT_OPTIONS = 11,
            PHASE = 12, CAPABILITY = 13,
            CLOCK = 20, RESOURCES = 21, PROCESS_CPU = 22, THREAD_CPU = 23, PROC_COVERAGE = 24,
            TOUCH = 25, TOUCH_WRITE = 26, TOUCH_DONE = 27, BITMAP = 28, STORE = 29, PROCESS_MEMORY = 30, INPUT_DROP = 31,
            MAIN_CPU = 32, MAIN_SCHED = 33, PROCESS_IO = 34, UID_NETWORK = 35,
            DEVICE_COUNTER = 36, PRESSURE = 37, SAMPLER = 38, DETAIL_COVERAGE = 39, MAIN_CPU_SPLIT = 93;

    private PerformanceCapture() {}

    private static boolean load() {
        try {
            System.loadLibrary("idroidpanel");
            return true;
        } catch (LinkageError e) {
            return false;
        }
    }

    private static native boolean bind(String path, long token);
    private static native void sampleSurfacePool(long token);
    private static native void record(long token, int event, long begin, long end, long source,
                                      long a, long b, long c);
    private static native long process(long token, int pid, long startTicks);
    private static native long[] writerTarget(long token);

    static boolean selected(Context c) {
        return c.getSharedPreferences(PREF, Context.MODE_PRIVATE).getBoolean("enabled", false);
    }

    static void select(Context c, boolean enabled) {
        c.getSharedPreferences(PREF, Context.MODE_PRIVATE).edit().putBoolean("enabled", enabled).commit();
    }

    static boolean effective() { return boot != 0; }

    static boolean nextTinyTownOpens(Context c) {
        return (c.getSharedPreferences(PREF, Context.MODE_PRIVATE).getLong("phase_sequence", 0) & 1) == 0;
    }

    static synchronized boolean markTinyTown(Context c) {
        if (!effective() || !selected(c)) return false;
        android.content.SharedPreferences prefs = c.getSharedPreferences(PREF, Context.MODE_PRIVATE);
        long sequence = prefs.getLong("phase_sequence", 0);
        mark(PHASE, 0, (sequence & 1) == 0 ? 1 : 2, 1 + sequence / 2, 0);
        prefs.edit().putLong("phase_sequence", sequence + 1).apply();
        return true;
    }

    private static File directory(Context c) { return new File(c.getFilesDir(), "performance"); }

    private static void activeToken(Context c, long token) {
        android.content.SharedPreferences prefs = c.getSharedPreferences(PREF, Context.MODE_PRIVATE);
        if (prefs.getLong("active", 0) != token)
            prefs.edit().putLong("active", token).remove("phase_sequence").commit();
    }

    static synchronized void start(Context c) {
        stop(STOP);
        activeToken(c, 0);
        if (!selected(c) || !NATIVE) return;
        File dir = directory(c);
        File current = new File(dir, CURRENT);
        File staging = new File(dir, STAGING);
        long token = System.nanoTime() & Long.MAX_VALUE;
        if (token == 0) token = 1;
        try {
            Files.createDirectories(dir.toPath());
            Files.deleteIfExists(staging.toPath());
            try (RandomAccessFile out = new RandomAccessFile(staging, "rw")) {
                // Allocate actual blocks before mmap writers start. A sparse mapping can
                // SIGBUS in a native producer if the filesystem runs out of space.
                byte[] zeros = new byte[65536];
                for (long remaining = SIZE; remaining > 0; remaining -= zeros.length)
                    out.write(zeros, 0, (int) Math.min(remaining, zeros.length));
                out.seek(0);
                ByteBuffer h = ByteBuffer.allocate(40).order(ByteOrder.LITTLE_ENDIAN);
                h.putLong(MAGIC).putLong(token).putLong(System.nanoTime()).putLong(System.currentTimeMillis())
                        .putLong(Os.sysconf(OsConstants._SC_CLK_TCK));
                out.write(h.array());
            }
            Files.move(staging.toPath(), current.toPath(),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            // Remove only a superseded file created by earlier two-boot versions.
            new File(dir, "previous.bin").delete();
            if (attach(c, current, token, BOOT)) {
                activeToken(c, token);
            }
        } catch (IOException | RuntimeException e) {
            staging.delete();
            android.util.Log.w("IpaPerformance", "Cannot start performance recorder");
        }
    }

    static synchronized void reattach(Context c) {
        if (!selected(c) || !NATIVE || effective()) return;
        long token = c.getSharedPreferences(PREF, Context.MODE_PRIVATE).getLong("active", 0);
        if (token != 0) attach(c, new File(directory(c), CURRENT), token, REATTACH);
    }

    private static boolean attach(Context c, File current, long token, int event) {
        if (!bind(current.getPath(), token)) return false;
        file = current;
        boot = token;
        mark(event, 0, 0, 0, 0);
        Context app = c.getApplicationContext();
        recorderApp = app;
        sampler = new Thread(() -> sampleLoop(app, token), "ipa-performance");
        sampler.setDaemon(true);
        sampler.start();
        return true;
    }

    static synchronized void stop(int reason) {
        if (!effective()) return;
        mark(reason, 0, 0, 0, 0);
        boot = 0;
        if (sampler != null) sampler.interrupt();
        sampler = null;
        bind(null, 0);
        file = null;
        if (recorderApp != null) activeToken(recorderApp, 0);
        recorderApp = null;
    }

    static synchronized void enroll(ProcessBuilder process) {
        if (!effective()) return;
        process.environment().put("IPA_PERF_FILE", file.getPath());
        process.environment().put("IPA_PERF_BOOT", Long.toString(boot));
    }

    static void enrollGuest(Context c, ProcessBuilder process) {
        if (!effective()) return;
        enroll(process);
        IpaApps.App app = IpaApps.find(c, IpaApps.current(c));
        if (app == null || app.program == null) return;
        File root = new File(Kernel.home(c), "root");
        String prefix = root.getPath() + File.separator;
        String executable = new File(app.bundle, app.program).getPath();
        if (executable.startsWith(prefix))
            process.environment().put("IPA_PERF_APP", executable.substring(prefix.length() - 1));
    }

    static long token() { return boot; }

    static long now() { return boot == 0 ? 0 : System.nanoTime(); }

    static void mark(int event, long source, long a, long b, long c) {
        long token = boot;
        if (token == 0) return;
        long now = System.nanoTime();
        record(token, event, now, now, source, a, b, c);
    }

    static void duration(long token, int event, long start, long source, long a, long b, long c) {
        if (token != 0 && token == boot && start > 0)
            record(token, event, start, System.nanoTime(), source, a, b, c);
    }

    private static void sampleLoop(Context c, long token) {
        PowerManager power = c.getSystemService(PowerManager.class);
        android.app.ActivityManager activities = c.getSystemService(android.app.ActivityManager.class);
        android.app.ActivityManager.MemoryInfo memory = new android.app.ActivityManager.MemoryInfo();
        int uid = android.os.Process.myUid();
        File root = new File("/proc");
        long interval = System.nanoTime();
        long storeBytes = -1;
        boolean denied = false;
        int sample = 0;
        PerformanceDeviceProbe device = new PerformanceDeviceProbe(token);
        while (boot == token && !Thread.currentThread().isInterrupted()) {
            try {
                long sampleStart = System.nanoTime();
                long cpuStart = android.os.Debug.threadCpuTimeNanos();
                long elapsed = SystemClock.elapsedRealtimeNanos();
                sampled(token, CLOCK, 0, System.currentTimeMillis(), elapsed, 0);
                FetchProgress.State store = FetchProgress.read(c);
                if (store != null) {
                    long delta = storeBytes < 0 || store.fetched < storeBytes ? -1 : store.fetched - storeBytes;
                    sampled(token, STORE, 0, delta, store.prefetching() ? 1 : 0, store.failing() ? 1 : 0);
                    storeBytes = store.fetched;
                } else {
                    storeBytes = -1;
                }
                device.sample(token);
                sampleSurfacePool(token);
                sampleWriter(token);
                activities.getMemoryInfo(memory);
                int thermal = Build.VERSION.SDK_INT >= 29 && power != null ? power.getCurrentThermalStatus() : -1;
                duration(token, RESOURCES, interval, 0, thermal, memory.availMem, memory.lowMemory ? 1 : 0);
                interval = System.nanoTime();
                if (!denied) {
                    String[] entries = root.list();
                    if (entries == null) {
                        denied = true;
                        sampled(token, PROC_COVERAGE, 0, 0, 0, 1);
                    } else {
                        int owned = 0, measured = 0, errors = 0;
                        boolean detailed = (sample++ & 3) == 0;
                        int threadBudget = detailed ? 8 : 0;
                        int helperBudget = detailed ? 3 : 0; // reserve capacity for exact writer
                        int leaderCount = 0, schedCount = 0, ioCount = 0;
                        for (String entry : entries) {
                            if (entry.isEmpty() || entry.charAt(0) < '0' || entry.charAt(0) > '9') continue;
                            String dir = "/proc/" + entry;
                            try {
                                if (Os.stat(dir).st_uid != uid) continue;
                                if (++owned > 64) break;
                                ProcStat stat = new ProcStat(dir);
                                int pid = Integer.parseInt(entry);
                                long id = process(token, pid, stat.start);
                                int role = role(dir);
                                if (id != 0) {
                                    sampled(token, PROCESS_CPU, id, stat.ticks, stat.faults, role);
                                    sampled(token, PROCESS_MEMORY, id, stat.rss, stat.minorFaults, stat.majorFaults);
                                    ++measured;
                                    if ((role != 0 || pid == android.os.Process.myPid()) && leaderCount < 64) {
                                        ++leaderCount;
                                        if (sampleLeader(token, dir, id, stat)) ++schedCount;
                                        if (detailed && sampleIo(token, dir, id)) ++ioCount;
                                    }
                                    if ((role == 7 || role == 8 || role == 9) && helperBudget > 0) {
                                        --helperBudget;
                                        threads(token, dir, id, true);
                                    } else if (role == 2 && threadBudget > 0) {
                                        threads(token, dir, id, false);
                                        --threadBudget;
                                    }
                                }
                            } catch (IOException | ErrnoException | RuntimeException e) {
                                ++errors;
                            }
                        }
                        sampled(token, PROC_COVERAGE, 0, owned, measured, errors);
                        sampled(token, DETAIL_COVERAGE, detailed ? 1 : 0, leaderCount, schedCount, ioCount);
                    }
                }
                long cpuEnd = android.os.Debug.threadCpuTimeNanos();
                duration(token, SAMPLER, sampleStart, 0,
                        cpuStart >= 0 && cpuEnd >= cpuStart ? cpuEnd - cpuStart : -1, 0, 0);
                Thread.sleep(1000);
            } catch (InterruptedException e) {
                return;
            } catch (RuntimeException e) {
                android.util.Log.w("IpaPerformance", "Resource sampler ended");
                return;
            }
        }
    }

    static void sampled(long token, int event, long source, long a, long b, long c) {
        if (boot != token) return;
        long now = System.nanoTime();
        record(token, event, now, now, source, a, b, c);
    }

    // Keep the existing sample cadence and proc fields. BufferedReader grows
    // across reads, so long stat lines remain intact without 8K chars per file.
    private static String procLine(String path) throws IOException {
        try (BufferedReader in = new BufferedReader(new FileReader(path), 512)) {
            String line = in.readLine();
            return line == null ? "" : line;
        }
    }

    static long processAlias(long token, int pid) {
        if (token == 0 || token != boot || pid <= 0) return 0;
        try {
            ProcStat stat = new ProcStat("/proc/" + pid);
            return process(token, pid, stat.start);
        } catch (IOException | RuntimeException unavailable) {
            return 0;
        }
    }

    private static int role(String dir) {
        final String exe;
        try {
            exe = Os.readlink(dir + "/exe");
        } catch (ErrnoException e) {
            return 0;
        }
        if (exe.endsWith("/libgpuhost.so")) return 3;
        if (exe.endsWith("/libfwprep.so")) return 4;
        if (!exe.endsWith("/libikernel.so")) return 0;
        try {
            String name = procLine(dir + "/comm");
            if (name.equals("MTLCompilerServ")) return 7;
            if (name.equals("AudioConverterH")) return 8;
            if (name.equals("audiomxd")) return 9;
            if (name.startsWith("WebKit") || name.startsWith("com.apple.WebK")) return 5;
            if (name.equals("backboardd") || name.equals("SpringBoard") || name.equals("IPABoard")) return 6;
        } catch (IOException ignored) {
            // Executable still identifies a guest process.
        }
        return 2;
    }

    // Exact active writer, independent of directory order and helper budget.
    // 122: source speaker generation, alias, sampler identity, status
    // (0 success, 1 not enrolled, 2 missing identity, 3 stale/reused/changed,
    // 4 unavailable schedstat, 5 stale producer heartbeat). Private pid/start keys never enter exports.
    private static void sampleWriter(long token) {
        long[] t = writerTarget(token);
        if (t == null || t.length != 8) {
            sampled(token, 122, 0, 0, 0, 1);
            return;
        }
        int status = 2;
        if (t[6] != 0 && t[7] != 0) {
            int pid = (int)(t[6] >>> 32), tid = (int)(t[7] >>> 32);
            String dir = "/proc/" + pid, task = dir + "/task/" + tid;
            try {
                status = 3;
                ProcStat proc = new ProcStat(dir), first = new ProcStat(task);
                if ((proc.start & 0xffffffffL) == (t[6] & 0xffffffffL) &&
                        (first.start & 0xffffffffL) == (t[7] & 0xffffffffL)) {
                    status = 4;
                    String[] sched = procLine(task + "/schedstat").trim().split("\\s+");
                    long run = Long.parseLong(sched[0]), queued = Long.parseLong(sched[1]),
                            slices = Long.parseLong(sched[2]);
                    ProcStat last = new ProcStat(task), procLast = new ProcStat(dir);
                    long[] current = writerTarget(token);
                    status = 3;
                    if (last.start == first.start && procLast.start == proc.start &&
                            current != null && current.length == 8 &&
                            current[0] == t[0] && current[1] == t[1] && current[2] == t[2] &&
                            current[3] == t[3] && current[4] == t[4] &&
                            current[6] == t[6] && current[7] == t[7]) {
                        status = 4;
                        if (run >= 0 && queued >= 0 && slices > 0) {
                            sampled(token, 115, t[4], last.userTicks, last.systemTicks, last.state);
                            sampled(token, 116, t[4], run, queued, slices);
                            // Same identity-checked /proc/stat read: actual nice and Linux
                            // scheduling class, not the guest-requested QoS policy.
                            sampled(token, 125, t[4], last.nice, last.policy, 0);
                            status = System.nanoTime() - current[5] > 3000000000L ? 5 : 0;
                        }
                    }
                }
            } catch (IOException | RuntimeException ignored) {
                // Explicit coverage failure instead of silently sampling another task.
            }
        }
        sampled(token, 122, t[0], t[3], t[4], status);
    }

    private static void threads(long token, String dir, long owner, boolean helper) {
        String[] entries = new File(dir, "task").list();
        if (entries == null) {
            if (helper) sampled(token, 109, owner, 0, 0, 1);
            return;
        }
        int count = 0, measured = 0;
        for (String entry : entries) {
            if (++count > 8) break;
            try {
                ProcStat stat = new ProcStat(dir + "/task/" + entry);
                long id = process(token, Integer.parseInt(entry), stat.start);
                if (id != 0) {
                    ++measured;
                    sampled(token, THREAD_CPU, owner, id, stat.ticks, stat.faults);
                    if (helper) {
                        sampled(token, 115, id, stat.userTicks, stat.systemTicks, stat.state);
                        String[] sched = procLine(dir + "/task/" + entry + "/schedstat").trim().split("\\s+");
                        if (sched.length >= 3)
                            sampled(token, 116, id, Long.parseLong(sched[0]), Long.parseLong(sched[1]),
                                    Long.parseLong(sched[2]));
                    }
                }
            } catch (IOException | RuntimeException ignored) {
                // An exiting thread has no sample for this interval.
            }
        }
        if (helper) sampled(token, 109, owner, entries.length, measured, 0);
    }

    private static boolean sampleLeader(long token, String dir, long owner, ProcStat processStat) {
        // /proc/pid/stat is group CPU time. /proc/pid/task/pid/stat is only its leader.
        String task = dir + "/task/" + new File(dir).getName();
        try {
            ProcStat thread = new ProcStat(task);
            if (thread.start != processStat.start) return false;
            sampled(token, MAIN_CPU, owner, thread.ticks, thread.state, thread.cpu);
            // Already parsed from the same /proc stat; no additional device polling.
            sampled(token, MAIN_CPU_SPLIT, owner, thread.userTicks, thread.systemTicks, 0);
            String[] sched = procLine(task + "/schedstat").trim().split("\\s+");
            if (sched.length < 3) return false;
            long running = Long.parseLong(sched[0]), queued = Long.parseLong(sched[1]);
            long slices = Long.parseLong(sched[2]);
            if (running < 0 || queued < 0 || slices < 0 || (running == 0 && slices == 0)) return false;
            sampled(token, MAIN_SCHED, owner, running, queued, slices);
            return true;
        } catch (IOException | RuntimeException ignored) {
            return false;
        }
    }

    private static boolean sampleIo(long token, String dir, long owner) {
        long read = -1, written = -1;
        try (BufferedReader in = new BufferedReader(new FileReader(dir + "/io"))) {
            String line;
            while ((line = in.readLine()) != null) {
                if (line.startsWith("read_bytes:")) read = Long.parseLong(line.substring(11).trim());
                if (line.startsWith("write_bytes:")) written = Long.parseLong(line.substring(12).trim());
            }
            if (read < 0 || written < 0) return false;
            sampled(token, PROCESS_IO, owner, read, written, 0);
            return true;
        } catch (IOException | RuntimeException ignored) {
            return false;
        }
    }

    private static final class ProcStat {
        final long start, ticks, userTicks, systemTicks, faults, minorFaults, majorFaults, rss, state, cpu, nice, policy;
        ProcStat(String dir) throws IOException {
            String line = procLine(dir + "/stat");
            int end = line.lastIndexOf(')');
            if (end < 0) throw new IOException("invalid stat");
            String rest = line.substring(end + 2);
            String[] fields = rest.split(rest.contains("  ") ? " +" : " ");
            if (fields.length < 22) throw new IOException("short stat");
            start = Long.parseLong(fields[19]);
            userTicks = Long.parseLong(fields[11]);
            systemTicks = Long.parseLong(fields[12]);
            ticks = userTicks + systemTicks;
            minorFaults = Long.parseLong(fields[7]);
            majorFaults = Long.parseLong(fields[9]);
            faults = minorFaults + majorFaults;
            rss = Long.parseLong(fields[21]);
            state = fields[0].charAt(0);
            cpu = fields.length > 36 ? Long.parseLong(fields[36]) : -1;
            nice = Long.parseLong(fields[16]); // proc stat field 19 (signed nice)
            policy = fields.length > 38 ? Long.parseLong(fields[38]) : -1; // field 41
        }
    }

    // Open under the rotation lock. A snapshot keeps its inode during a new boot.
    private static synchronized RandomAccessFile snapshot(Context c) {
        if (!selected(c) || !effective()) return null;
        RandomAccessFile current = snapshot(new File(directory(c), CURRENT));
        if (current == null) return null;
        try {
            byte[] header = new byte[16];
            current.readFully(header);
            ByteBuffer h = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);
            if (h.getLong(0) == MAGIC && h.getLong(8) == boot) {
                current.seek(0);
                return current;
            }
        } catch (IOException ignored) { }
        try { current.close(); } catch (IOException ignored) { }
        return null;
    }

    private static RandomAccessFile snapshot(File file) {
        try {
            return new RandomAccessFile(file, "r");
        } catch (IOException ignored) {
            return null;
        }
    }

    static void append(Context c, ZipOutputStream out) throws IOException {
        if (!selected(c)) return;
        try (RandomAccessFile current = snapshot(c)) {
            if (current != null) export(current, "performance-current.jsonl", out);
        }
    }

    private static void line(java.io.OutputStream out, String value) throws IOException {
        out.write((value + "\n").getBytes(StandardCharsets.US_ASCII));
    }

    private static void export(RandomAccessFile in, String name, ZipOutputStream out) throws IOException {
        long size = in.length();
        if (size != SIZE && size != SIZE_V1) return;
        boolean legacy = size == SIZE_V1;
        int[] slots = legacy ? SLOTS_V1 : SLOTS;
        byte[] headerBytes = new byte[192];
        ByteBuffer h = ByteBuffer.wrap(headerBytes).order(ByteOrder.LITTLE_ENDIAN);
        in.readFully(headerBytes);
        long magic = h.getLong(0);
        if (legacy ? magic != MAGIC_V1 : (magic != MAGIC && magic != MAGIC_V2)) return;
        long origin = h.getLong(16);
        out.putNextEntry(new ZipEntry(name));
        java.io.BufferedOutputStream entry = new java.io.BufferedOutputStream(out, 64 * 1024);
        line(entry, "{\"schema\":" + (legacy ? 1 : magic == MAGIC_V2 ? 2 : 3) + ",\"boot\":" + h.getLong(8) + ",\"clock\":\"monotonic_ns\""
                + ",\"origin\":" + origin + ",\"wall_ms\":" + h.getLong(24)
                + ",\"cpu_ticks_per_second\":" + h.getLong(32) + "}");
        byte[] recordBytes = new byte[RECORD];
        byte[] sequenceBytes = new byte[8];
        ByteBuffer r = ByteBuffer.wrap(recordBytes).order(ByteOrder.LITTLE_ENDIAN);
        ByteBuffer sequence = ByteBuffer.wrap(sequenceBytes).order(ByteOrder.LITTLE_ENDIAN);
        long base = HEADER;
        for (int p = 0; p < slots.length; ++p) {
            long end = h.getLong(64 + p * 8);
            boolean journal = p == 6;
            long last = journal ? Math.min(end, slots[p]) : end;
            long first = journal ? 1 : Math.max(1, last - slots[p] + 1L);
            long missing = 0;
            for (long seq = first; seq <= last && seq > 0; ++seq) {
                long offset = base + ((seq - 1) % slots[p]) * RECORD;
                in.seek(offset);
                in.readFully(recordBytes);
                in.seek(offset);
                in.readFully(sequenceBytes);
                if (r.getLong(0) != seq || sequence.getLong(0) != seq || !validEvent(p, r.getLong(24))) {
                    ++missing;
                    continue;
                }
                line(entry, "[" + p + "," + seq + "," + r.getLong(24) + "," + r.getLong(8)
                        + "," + r.getLong(16) + "," + r.getLong(32) + "," + r.getLong(40)
                        + "," + r.getLong(48) + "," + r.getLong(56) + "]");
            }
            line(entry, "{\"partition\":" + p + ",\"cutoff\":" + end + ",\"overwritten\":" + (first - 1)
                    + ",\"missing\":" + missing + ",\"dropped\":" + h.getLong(64 + (slots.length + p) * 8) + "}");
            base += slots[p] * (long) RECORD;
        }
        entry.flush();
        out.closeEntry();
    }

    private static boolean validEvent(int partition, long event) {
        switch (partition) {
            case 0: return event >= 1 && event <= 13;
            case 1: return (event >= 20 && event <= 31) || event == 97 || event == 109 || event == 110 || event == 115 || event == 116 || event == 120 || event == 122 || event == 125;
            case 2: return (event >= 40 && event <= 53) || event == 92 || event == 94 || event == 95 || event == 96 || event == 98 || event == 99 || (event >= 100 && event <= 107) || (event >= 112 && event <= 114) || event == 117 || event == 118 || event == 119 || event == 121 || event == 123 || event == 124 || event == 127 || (event >= 128 && event <= 137);
            case 3: return event >= 60 && event <= 77;
            case 4: return event >= 80 && event <= 86;
            case 5: return event == 27 || event == 42 || event == 44 || event == 46
                    || event == 51 || event == 53 || event == 64 || event == 68;
            case 6: return event == 40 || event == 41 || event == 49 || event == 60 || event == 61
                    || event == 62 || event == 70 || event == 85 || event == 108 || event == 111;
            case 7: return (event >= 87 && event <= 91) || event == 93 || (event >= 32 && event <= 39);
            default: return false;
        }
    }
}
