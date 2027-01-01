// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

// Event 122. Keep private process keys out of exported data.
final class WriterIdentity {
    static int initial(long[] t, long process, long thread) {
        if ((process & 0xffffffffL) != (t[6] & 0xffffffffL)) return 6;
        if ((thread & 0xffffffffL) != (t[7] & 0xffffffffL)) return 7;
        return 0;
    }

    static int recheck(long[] t, long[] now, boolean sameProcess, boolean sameThread) {
        if (!sameProcess) return 8;
        if (!sameThread) return 9;
        if (now == null || now.length != 8) return 10;
        // The producer heartbeat at index 5 can advance during sampling.
        for (int i = 0; i < 8; i++) if (i != 5 && t[i] != now[i]) return 11;
        return 0;
    }
}
