// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.util.function.Supplier;

/** App-mode input. Hiding the keys leaves the HID device attached across fields. */
final class NumberPad extends LinearLayout {
    static final int STANDARD = 0, PAD = 1, SERVICES = 2;
    static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("keyboard_options", Context.MODE_PRIVATE);
    }
    static int mode(Context c) {
        int m = prefs(c).getInt("mode", STANDARD);
        return m == PAD || m == SERVICES ? m : STANDARD;
    }
    private final TextView handle;
    private final LinearLayout keys;

    NumberPad(Context c, Supplier<PanelLink> link) {
        super(c);
        setOrientation(VERTICAL);
        setGravity(Gravity.END);
        handle = button("123", 16, 0xff2253a5);
        handle.setContentDescription("Show number pad");
        handle.setOnClickListener(v -> expand(true));
        addView(handle, new LayoutParams(dp(60), dp(48)));
        keys = new LinearLayout(c);
        keys.setOrientation(VERTICAL);
        keys.setPadding(dp(5), dp(4), dp(5), dp(5));
        keys.setBackground(shape(0xff1d2330));
        keys.setClickable(true);
        TextView hide = button("Hide number pad  ⌄", 15, 0xff1d2330);
        hide.setOnClickListener(v -> collapse());
        keys.addView(hide, new LayoutParams(-1, dp(48)));
        String labels = "123456789+0\b";
        for (int r = 0; r < 4; r++) {
            LinearLayout row = new LinearLayout(c);
            keys.addView(row, new LayoutParams(-1, dp(54)));
            for (int i = 0; i < 3; i++) {
                char key = labels.charAt(3*r+i);
                TextView b = button(key == '\b' ? "⌫" : String.valueOf(key), 23, 0xff373f50);
                if (key == '\b') b.setContentDescription("Backspace");
                b.setOnClickListener(v -> {
                    if (!link.get().padTap(key))
                        Toast.makeText(c, "Number pad unavailable. Check the guest connection and keyboard slots.", Toast.LENGTH_SHORT).show();
                });
                LayoutParams lp = new LayoutParams(0, -1, 1);
                lp.setMargins(dp(3), dp(3), dp(3), dp(3));
                row.addView(b, lp);
            }
        }
        addView(keys, new LayoutParams(-1, -2));
        expand(false);
    }

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private GradientDrawable shape(int color) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(14));
        return bg;
    }

    private TextView button(String label, int sp, int color) {
        TextView b = new TextView(getContext());
        b.setText(label);
        b.setTextColor(0xffffffff);
        b.setTextSize(sp);
        b.setGravity(Gravity.CENTER);
        b.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x44ffffff), shape(color), null));
        b.setFocusable(false);
        return b;
    }

    private void expand(boolean open) {
        handle.setVisibility(open ? GONE : VISIBLE);
        keys.setVisibility(open ? VISIBLE : GONE);
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(open ? -1 : -2, -2, Gravity.BOTTOM | Gravity.END);
        p.setMargins(dp(8), 0, dp(8), dp(8));
        setLayoutParams(p);
    }

    boolean collapse() {
        if (keys.getVisibility() != View.VISIBLE) return false;
        expand(false);
        return true;
    }
}
