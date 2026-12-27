// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;
import java.util.ArrayList;
import java.util.List;
import java.nio.ByteBuffer;

public final class PadKeysTest {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }
    private static void tap(char key, int... expected) {
        ByteBuffer b = PadKeys.tap(key, 0x4b4b4449);
        b.flip();
        for (int usage : expected) {
            check(b.getInt() == 0x4b4b4449 && b.getInt() == 7 && b.getInt() == 7);
            check(b.getInt() == Math.abs(usage) && b.getInt() == (usage > 0 ? 1 : 0));
        }
        check(!b.hasRemaining());
    }
    public static void main(String[] args) {
        String digits = "1234567890";
        for (int i = 0; i < digits.length(); i++) tap(digits.charAt(i), 30+i, -30-i);
        tap('\b', 42, -42);
        tap('+', 225, 46, -46, -225);
        List<String> boot = new ArrayList<>();
        PadKeys.boot(boot);
        PadKeys.boot(boot);
        check(boot.size() == 7 && boot.get(0).equals("--keyboard") && boot.get(1).equals("7"));
        check(boot.get(4).equals("513") && boot.get(5).length() == 36);
        boot.set(6, "Real USB device");
        PadKeys.boot(boot);
        check(boot.size() == 7 && boot.get(6).equals("Real USB device"));
        System.out.println("Number pad HID packets and physical keyboard precedence passed");
    }
}
