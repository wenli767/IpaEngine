// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.net.TrafficStats;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;
import java.util.ArrayList;

/** Read bounded, public device counters from the existing sampler thread. */
final class PerformanceDeviceProbe {
    static final int GPU_CLOCK = 1, GPU_BUSY = 2, GPU_MEMORY = 3, CPU_CLOCK = 4, PRESSURE = 5, NETWORK = 6;
    private static final String KGSL = "/sys/class/kgsl/kgsl-3d0/";
    private final ArrayList<Counter> counters = new ArrayList<>();
    private boolean networkAvailable = true, networkProbed;
    private final int uid = android.os.Process.myUid();

    PerformanceDeviceProbe(long token) {
        counters.add(new Counter(token, GPU_CLOCK, 0, KGSL + "gpuclk", KGSL + "devfreq/cur_freq"));
        counters.add(new Counter(token, GPU_BUSY, 0, KGSL + "gpubusy"));
        counters.add(new Counter(token, GPU_MEMORY, 0, KGSL + "gpumem_mapped"));
        // Conventional CPUFreq policy names are keyed by their first CPU.
        File policies = new File("/sys/devices/system/cpu/cpufreq");
        String[] entries;
        try {
            entries = policies.list();
        } catch (SecurityException e) {
            entries = null;
        }
        int count = 0;
        if (entries != null) {
            for (String name : entries) {
                if (!name.matches("policy[0-9]{1,3}") || count == 16) continue;
                int index = Integer.parseInt(name.substring(6));
                counters.add(new Counter(token, CPU_CLOCK, index, new File(policies, name + "/scaling_cur_freq").getPath()));
                ++count;
            }
        }
        if (count == 0) capability(token, CPU_CLOCK, 0, false);
        String[] pressure = {"cpu", "memory", "io"};
        for (int i = 0; i < pressure.length; ++i) {
            counters.add(new Counter(token, PRESSURE, i + 1, "/proc/pressure/" + pressure[i]));
        }
    }

    void sample(long token) {
        for (Counter counter : counters) counter.sample(token);
        if (networkAvailable) {
            long rx, tx;
            try {
                rx = TrafficStats.getUidRxBytes(uid);
                tx = TrafficStats.getUidTxBytes(uid);
            } catch (RuntimeException e) {
                // Optional Android telemetry cannot stop the sampling loop.
                rx = tx = -1;
            }
            boolean available = rx >= 0 && tx >= 0;
            if (!networkProbed || !available) capability(token, NETWORK, 0, available);
            networkAvailable = available;
            networkProbed = true;
            if (available) PerformanceCapture.sampled(token, PerformanceCapture.UID_NETWORK, 0, rx, tx, 0);
        }
    }

    private static void capability(long token, int kind, int index, boolean available) {
        PerformanceCapture.sampled(token, PerformanceCapture.CAPABILITY, kind, index, available ? 1 : 0, 0);
    }

    private static final class Counter {
        private final int kind, index;
        private String file;
        private int failures;

        Counter(long token, int kind, int index, String... candidates) {
            this.kind = kind;
            this.index = index;
            for (String candidate : candidates) {
                try {
                    read(candidate);
                    file = candidate;
                    break;
                } catch (IOException | RuntimeException ignored) {
                    // Unreadable, unsupported or absent on this build.
                }
            }
            capability(token, kind, index, file != null);
        }

        void sample(long token) {
            if (file == null) return;
            try {
                long[] values = read(file);
                if (kind == PRESSURE) {
                    PerformanceCapture.sampled(token, PerformanceCapture.PRESSURE, index, values[0], values[1], 0);
                } else {
                    PerformanceCapture.sampled(token, PerformanceCapture.DEVICE_COUNTER,
                            kind, index, values[0], values[1]);
                }
                failures = 0;
            } catch (IOException | RuntimeException ignored) {
                if (++failures == 3) {
                    file = null;
                    capability(token, kind, index, false);
                }
            }
        }

        private long[] read(String path) throws IOException {
            if (kind == PRESSURE) {
                try (BufferedReader in = new BufferedReader(new FileReader(path))) {
                    long some = total(in.readLine(), "some ");
                    long full = total(in.readLine(), "full ");
                    if (some < 0) throw new IOException("missing pressure total");
                    return new long[]{some, full};
                }
            }
            String[] fields = EngineUsage.line(path).trim().split("\\s+");
            long value = Long.parseLong(fields[0]);
            long total = kind == GPU_BUSY && fields.length >= 2 ? Long.parseLong(fields[1]) : 0;
            if (value < 0 || (kind == GPU_BUSY && (fields.length < 2 || total < value)))
                throw new IOException("invalid device counter");
            return new long[]{value, total};
        }

        private static long total(String line, String prefix) {
            if (line == null || !line.startsWith(prefix)) return -1;
            int at = line.lastIndexOf(" total=");
            return at < 0 ? -1 : Long.parseLong(line.substring(at + 7).trim());
        }
    }
}
