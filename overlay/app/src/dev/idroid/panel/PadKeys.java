// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Collections;
import java.util.List;

/** A HID keyboard on the last free slot. No text buffer, clipboard or per-key logging. */
final class PadKeys {
    static final int SLOT = 7;
    static final String NAME = "IPAEngine Number Pad";
    static final String UUID = "4a851cb3-66b2-4934-907e-6e8489db05d4";
    static final int FLAGS = 1 | (1 << 9); // present, left Shift (for +)
    private PadKeys() {}

    static void boot(List<String> cmd) {
        for (int i = 0; i + 1 < cmd.size(); i++)
            if ("--keyboard".equals(cmd.get(i)) && Integer.toString(SLOT).equals(cmd.get(i+1))) return;
        Collections.addAll(cmd, "--keyboard", Integer.toString(SLOT), "0", "0", Integer.toString(FLAGS), UUID, NAME);
    }

    static ByteBuffer tap(char key, int magic) {
        int usage;
        if (key >= '1' && key <= '9') usage = 0x1e + key - '1';
        else if (key == '0') usage = 0x27;
        else if (key == '+') usage = 0x2e;
        else if (key == '\b') usage = 0x2a;
        else throw new IllegalArgumentException("Unsupported key");
        ByteBuffer b = ByteBuffer.allocate(key == '+' ? 80 : 40).order(ByteOrder.LITTLE_ENDIAN);
        if (key == '+') event(b, magic, 0xe1, 1);
        event(b, magic, usage, 1);
        event(b, magic, usage, 0);
        if (key == '+') event(b, magic, 0xe1, 0);
        return b;
    }

    private static void event(ByteBuffer b, int magic, int usage, int down) {
        b.putInt(magic).putInt(SLOT).putInt(7).putInt(usage).putInt(down);
    }
}
