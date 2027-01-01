// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.Icon;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Map;

/**
 * The IPAs installed in iOS, as the home screen shows them: opening one, uninstalling it and
 * pinning it to Android's launcher. App mode (root/private/var/idroid/app-mode) names the app
 * iOS opens. While iOS runs, a byte in the FIFO app-open there has ipa-board end the app that
 * runs and open the named one, if any.
 */
final class IpaApps {
    /** App mode's word for "no app": iOS starts only to install (ipa-board opens nothing). */
    static final String NONE = "-";
    /** The extra of a pinned shortcut's intent: the bundle ID OpenActivity opens. */
    static final String EXTRA_APP = "ipa";
    /** The extra of a pinned shortcut's intent: whether its app is gone, and its icon grey. */
    private static final String EXTRA_GONE = "gone";
    /** A pinned shortcut's ID is this and the bundle ID. */
    private static final String SHORTCUT = "ipa:";

    /** An installed app. */
    static final class App {
        final String id, name;
        /** Its program's file name (CFBundleExecutable), or null. */
        final String program;
        final File bundle;

        App(String id, String name, String program, File bundle) {
            this.id = id;
            this.name = name;
            this.program = program;
            this.bundle = bundle;
        }
    }

    private IpaApps() { }

    private static File root(Context c) {
        return new File(Kernel.home(c), "root");
    }

    private static File appModeFile(Context c) {
        return new File(root(c), "private/var/idroid/app-mode");
    }

    /** The installed apps, by name; iDroid's own helpers left out. Not on the main thread. */
    static List<App> list(Context c) {
        List<App> apps = new ArrayList<>();
        File[] containers = new File(root(c), "private/var/containers/Bundle/Application").listFiles();
        if (containers == null) return apps;
        for (File container : containers) {
            File[] bundles = container.listFiles((d, n) -> n.endsWith(".app"));
            if (bundles == null) continue;
            for (File bundle : bundles) {
                Map<String, String> info = info(bundle);
                String id = info == null ? null : info.get("CFBundleIdentifier");
                if (id == null || id.startsWith("dev.idroid.")) continue;
                String name = info.get("CFBundleDisplayName");
                if (name == null || name.isEmpty()) name = info.get("CFBundleName");
                if (name == null || name.isEmpty()) name = bundle.getName().replaceFirst("\\.app$", "");
                apps.add(new App(id, name, info.get("CFBundleExecutable"), bundle));
            }
        }
        Collections.sort(apps, (a, b) -> a.name.compareToIgnoreCase(b.name));
        return apps;
    }

    private static Map<String, String> info(File bundle) {
        File plist = new File(bundle, "Info.plist");
        if (!plist.isFile() || plist.length() > (4 << 20)) return null;
        try {
            return IpaPayload.read(Files.readAllBytes(plist.toPath()));
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    /** The installed app with bundle ID `id`, or null. Not on the main thread. */
    static App find(Context c, String id) {
        for (App app : list(c)) if (app.id.equals(id)) return app;
        return null;
    }

    /** The app's icon: the biggest AppIcon / Icon PNG of its bundle (an iPhone's), or null. */
    static Bitmap icon(App app) {
        File[] pngs = app.bundle.listFiles((d, n) -> (n.startsWith("AppIcon") || n.startsWith("Icon"))
                && n.endsWith(".png") && !n.contains("~ipad"));
        File best = null;
        if (pngs != null) for (File f : pngs) if (best == null || f.length() > best.length()) best = f;
        return best == null ? null : CgbiPng.decode(best);
    }

    /** The bundle ID app mode opens now, or "" for none. */
    static String current(Context c) {
        try {
            String s = new String(Files.readAllBytes(appModeFile(c).toPath()), StandardCharsets.UTF_8).trim();
            int space = s.indexOf(' ');
            return space < 0 ? s : s.substring(0, space);
        } catch (IOException e) {
            return "";
        }
    }

    private static void setCurrent(Context c, String id) throws IOException {
        File f = appModeFile(c), whole = new File(f.getPath() + ".new");
        f.getParentFile().mkdirs();
        Files.write(whole.toPath(), (id + "\n").getBytes(StandardCharsets.UTF_8));
        Files.move(whole.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
    }

    /** With no app chosen yet, iOS starts in app mode without one. */
    private static void prepareImport(Context c) {
        if (!current(c).isEmpty()) return;
        try {
            setCurrent(c, NONE);
        } catch (IOException e) {
            android.util.Log.w("IpaApps", "cannot write app mode", e);
        }
    }

    /**
     * For an import: starts iOS without its screen, unless it runs already. If it cannot start,
     * the panel opens and says why. Main thread.
     */
    static void startIos(Activity a) {
        Context c = a.getApplicationContext();
        prepareImport(c);
        BatteryLink.start(c);
        TorchLink.start(c);
        new Thread(() -> {
            synchronized (Kernel.class) {
                if (Kernel.boot(c) == Kernel.State.RUNNING) {
                    BackgroundService.start(c);
                    return;
                }
                BackgroundService.stop();
            }
            a.runOnUiThread(() -> {
                if (!a.isFinishing() && !a.isDestroyed()) showPanel(a);
            });
        }, "import-boot").start();
    }

    /**
     * Opens `app` in iOS: makes it app mode's and, if iOS runs another or the app has ended, has
     * iOS open it. An iOS with another app that takes no switch (ipa-board not up yet) is restarted. With `finish`, `a` ends
     * once the app's screen is started.
     */
    static void open(Activity a, App app, boolean finish) {
        Context c = a.getApplicationContext();
        boolean other = !app.id.equals(current(c));
        try {
            setCurrent(c, app.id);
        } catch (IOException e) {
            android.widget.Toast.makeText(a, e.toString(), android.widget.Toast.LENGTH_LONG).show();
            if (finish) a.finish();
            return;
        }
        PerformanceCapture.mark(PerformanceCapture.APP_OPEN, 0, 0, 0, 0);
        new Thread(() -> {
            boolean running = (other || ended(app)) && Kernel.panelAnswers(c);
            boolean switched = running && switchApp(c);
            boolean restart = running && other && !switched;
            if (restart) Kernel.restart(c);  // stops iOS; the panel's next start boots it
            a.runOnUiThread(() -> {
                if (restart) MainActivity.finishVisible();
                else if (switched) MainActivity.showStartScreen();
                showPanel(a);
                if (finish) a.finish();
            });
        }, "open-ipa").start();
    }

    /**
     * Opens the app with bundle ID `id` without a wait. Main thread. False, with nothing
     * changed, if it is not installed or iOS runs another app and takes no switch.
     */
    static boolean openNow(Activity a, String id) {
        Context c = a.getApplicationContext();
        if (!id.equals(current(c))) {
            boolean running = Kernel.panelAnswers(c);
            if (find(c, id) == null || (running && !Installer.listening(openFifo(c)))) return false;
            try {
                setCurrent(c, id);
            } catch (IOException e) {
                android.util.Log.w("IpaApps", "cannot write app mode", e);
                return false;
            }
            if (running && switchApp(c)) MainActivity.showStartScreen();
        } else {
            new Thread(() -> {
                App app = find(c, id);
                if (app != null && ended(app) && Kernel.panelAnswers(c) && switchApp(c))
                    a.runOnUiThread(MainActivity::showStartScreen);
            }, "reopen-ipa").start();
        }
        showPanel(a);
        return true;
    }

    /** Whether no program of `app` runs. */
    private static boolean ended(App app) {
        return app.program != null && !EngineUsage.runs(app.program);
    }

    /** Starts the panel; one already open comes to the front rather than a second one. */
    private static void showPanel(Activity a) {
        a.startActivity(new Intent(a, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT));
    }

    private static File openFifo(Context c) {
        return new File(root(c), "private/var/idroid/app-open");
    }

    /** Has ipa-board open the app that app mode names now; false if it does not listen. */
    private static boolean switchApp(Context c) {
        HomeReady.forget(c);  // written again once the app has its first picture
        AppTurn.forget(c);
        MainActivity.awaitReady();
        return Installer.signal(openFifo(c), (byte) 'O');
    }

    /**
     * Uninstalls `app`: stops iOS if it runs, deletes the app's bundle container, the data
     * containers and the preferences of the app and its extensions, and asks ipa-board to
     * rebuild Launch Services' database at the next boot (root/private/var/idroid/ls-rebuild).
     * App mode falls back to "no app" if it named it, and a pinned shortcut turns grey.
     * Not on the main thread; false if a file stays.
     */
    static boolean uninstall(Context c, App app) {
        if (Kernel.panelAnswers(c)) Kernel.restart(c);
        File container = app.bundle.getParentFile();
        File bundles = new File(root(c), "private/var/containers/Bundle/Application");
        if (container == null || !bundles.equals(container.getParentFile())) return false;
        Bitmap icon = icon(app);  // for its shortcut
        List<String> others = new ArrayList<>();
        for (App a : list(c)) if (!a.id.equals(app.id)) others.add(a.id);
        boolean ok = FirmwareInstall.deleteTree(container);
        for (String kind : new String[] { "Application", "PluginKitPlugin" }) {
            File[] data = new File(root(c), "private/var/mobile/Containers/Data/" + kind).listFiles();
            if (data != null) for (File d : data) {
                File meta = new File(d, ".com.apple.mobile_container_manager.metadata.plist");
                if (!meta.isFile() || meta.length() > (1 << 20)) continue;
                try {
                    Map<String, String> m = IpaPayload.read(Files.readAllBytes(meta.toPath()));
                    String id = m == null ? null : m.get("MCMMetadataIdentifier");
                    if (app.id.equals(id) || owns(app.id, id, others)) ok &= FirmwareInstall.deleteTree(d);
                } catch (IOException | RuntimeException e) {
                    android.util.Log.w("IpaApps", "cannot read " + meta, e);
                }
            }
        }
        ok &= deletePreferences(new File(root(c), "private/var/mobile/Library/Preferences"), app.id, others);
        try {
            File marker = new File(root(c), "private/var/idroid/ls-rebuild");
            marker.getParentFile().mkdirs();
            marker.createNewFile();
            if (app.id.equals(current(c))) setCurrent(c, NONE);
        } catch (IOException e) {
            android.util.Log.w("IpaApps", "cannot mark the uninstall", e);
            ok = false;
        }
        if (app.id.equals(RecordLog.app(c))) RecordLog.clear(c);
        greyPin(c, app.id, icon);
        return ok;
    }

    /**
     * Deletes the preferences (NSUserDefaults) of the app `id` from `dir`, where iOS keeps
     * every app's: ID.plist, and those of its extensions and app groups. False if one stays.
     */
    static boolean deletePreferences(File dir, String id, List<String> others) {
        File[] files = dir.listFiles((d, n) -> n.endsWith(".plist"));
        boolean ok = true;
        if (files != null) for (File f : files) {
            String name = f.getName().substring(0, f.getName().length() - ".plist".length());
            if (f.isFile() && owns(id, name, others)) ok &= f.delete();
        }
        return ok;
    }

    /**
     * Whether `name`, a bundle ID or an app group (group.ID), is the app `id`'s: the ID itself
     * or one below it (ID.widget). Never one of Apple's, nor of an app in `others`, the bundle
     * IDs of the other installed apps.
     */
    static boolean owns(String id, String name, List<String> others) {
        if (name == null || id.isEmpty()) return false;
        if (name.startsWith("group.")) name = name.substring("group.".length());
        if (!isOrBelow(name, id) || isOrBelow(name, "com.apple")) return false;
        for (String other : others)
            if (other.length() > id.length() && isOrBelow(name, other)) return false;
        return true;
    }

    private static boolean isOrBelow(String name, String id) {
        return name.equals(id) || name.startsWith(id + ".");
    }

    /**
     * Closes the app that runs; iOS goes on without one. An iOS that takes no switch is
     * stopped. Not on the main thread.
     */
    static void close(Context c) {
        try {
            setCurrent(c, NONE);
        } catch (IOException e) {
            android.util.Log.w("IpaApps", "cannot write app mode", e);
            return;
        }
        if (!Installer.signal(openFifo(c), (byte) 'O') && Kernel.panelAnswers(c)) Kernel.restart(c);
    }

    private static String shortcutId(String id) {
        return SHORTCUT + id;
    }

    /**
     * Asks the launcher to pin a shortcut that opens `app` (OpenActivity with EXTRA_APP). The
     * icon is the app's, on an adaptive icon's layer: the visible middle 72 of 108 units.
     * False if the launcher cannot pin shortcuts.
     */
    static boolean pin(Context c, App app, Bitmap icon) {
        ShortcutManager sm = c.getSystemService(ShortcutManager.class);
        if (sm == null || !sm.isRequestPinShortcutSupported()) return false;
        ShortcutInfo info = new ShortcutInfo.Builder(c, shortcutId(app.id))
                .setShortLabel(app.name)
                .setIcon(shortcutIcon(c, icon))
                .setIntent(shortcutIntent(c, app.id))
                .build();
        try {
            if (sm.getPinnedShortcuts().stream().anyMatch(s -> s.getId().equals(info.getId())))
                sm.enableShortcuts(Collections.singletonList(info.getId()));
            return sm.requestPinShortcut(info, null);
        } catch (RuntimeException e) {
            android.util.Log.w("IpaApps", "cannot pin", e);
            return false;
        }
    }

    private static Intent shortcutIntent(Context c, String id) {
        return new Intent(Intent.ACTION_VIEW).setClass(c, OpenActivity.class)
                .putExtra(EXTRA_APP, id).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
    }

    /** The pinned shortcut of the app `id`, or null. */
    private static ShortcutInfo pinned(Context c, String id) {
        ShortcutManager sm = c.getSystemService(ShortcutManager.class);
        if (sm == null) return null;
        try {
            for (ShortcutInfo s : sm.getPinnedShortcuts()) if (s.getId().equals(shortcutId(id))) return s;
        } catch (RuntimeException e) {
            android.util.Log.w("IpaApps", "cannot read the shortcuts", e);
        }
        return null;
    }

    static boolean isPinned(Context c, String id) {
        return pinned(c, id) != null;
    }

    /** The name on the pinned shortcut of the app `id`, or null. */
    static CharSequence pinnedName(Context c, String id) {
        ShortcutInfo s = pinned(c, id);
        return s == null ? null : s.getShortLabel();
    }

    /**
     * Makes the pinned shortcuts match `apps`, the installed ones: the shortcut of an app that
     * is gone turns grey, and an app installed again gets its own icon back. Both start
     * OpenActivity. Not on the main thread.
     */
    static synchronized void syncPins(Context c, List<App> apps) {
        ShortcutManager sm = c.getSystemService(ShortcutManager.class);
        if (sm == null) return;
        try {
            for (ShortcutInfo s : sm.getPinnedShortcuts()) {
                if (!s.getId().startsWith(SHORTCUT)) continue;
                String id = s.getId().substring(SHORTCUT.length());
                App app = null;
                for (App a : apps) if (a.id.equals(id)) app = a;
                Intent i = s.getIntent();
                boolean opens = i != null && i.getComponent() != null
                        && OpenActivity.class.getName().equals(i.getComponent().getClassName());
                if (s.isEnabled() && opens && i.getBooleanExtra(EXTRA_GONE, false) == (app == null)) continue;
                setPin(c, sm, id, app, app == null ? null : icon(app));
            }
        } catch (RuntimeException e) {
            android.util.Log.w("IpaApps", "cannot update the shortcuts", e);
        }
    }

    /** Turns the pinned shortcut of the app `id`, just uninstalled, into its grey `icon`. */
    private static synchronized void greyPin(Context c, String id, Bitmap icon) {
        ShortcutManager sm = c.getSystemService(ShortcutManager.class);
        if (sm == null || !isPinned(c, id)) return;
        try {
            setPin(c, sm, id, null, icon);
        } catch (RuntimeException e) {
            android.util.Log.w("IpaApps", "cannot update the shortcut", e);
        }
    }

    /** Updates a pinned shortcut: to `app`, or to an app that is gone if that is null. */
    private static void setPin(Context c, ShortcutManager sm, String id, App app, Bitmap icon) {
        sm.enableShortcuts(Collections.singletonList(shortcutId(id)));  // earlier versions disabled it
        ShortcutInfo.Builder b = new ShortcutInfo.Builder(c, shortcutId(id))
                .setIntent(shortcutIntent(c, id).putExtra(EXTRA_GONE, app == null));
        if (app == null) b.setIcon(adaptive(grey(icon == null ? ownIcon(c) : icon)));
        else b.setShortLabel(app.name).setIcon(shortcutIcon(c, icon));
        if (!sm.updateShortcuts(Collections.singletonList(b.build())))
            android.util.Log.w("IpaApps", "the shortcut of " + id + " was not updated");
    }

    private static Icon shortcutIcon(Context c, Bitmap icon) {
        return icon == null ? Icon.createWithResource(c, R.mipmap.ic_launcher) : adaptive(icon);
    }

    /** IpaEngine's own icon on white. */
    private static Bitmap ownIcon(Context c) {
        Bitmap b = Bitmap.createBitmap(288, 288, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(b);
        canvas.drawColor(Color.WHITE);
        Drawable d = c.getDrawable(R.mipmap.ic_launcher);
        d.setBounds(0, 0, b.getWidth(), b.getHeight());
        d.draw(canvas);
        return b;
    }

    /** `icon` without color, at half strength on white. */
    private static Bitmap grey(Bitmap icon) {
        Bitmap b = Bitmap.createBitmap(icon.getWidth(), icon.getHeight(), Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(b);
        canvas.drawColor(Color.WHITE);
        ColorMatrix colors = new ColorMatrix();
        colors.setSaturation(0);
        Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);
        paint.setColorFilter(new ColorMatrixColorFilter(colors));
        paint.setAlpha(128);
        canvas.drawBitmap(icon, 0, 0, paint);
        return b;
    }

    private static Icon adaptive(Bitmap icon) {
        int size = 432, inset = size / 6;  // 108 units, 18 of margin
        Bitmap b = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(b);
        canvas.drawColor(edgeColor(icon));
        canvas.drawBitmap(icon, null, new Rect(inset, inset, size - inset, size - inset), null);
        return Icon.createWithAdaptiveBitmap(b);
    }

    /** The mean of the icon's border pixels: the layer's margin, seen only as the icon moves. */
    private static int edgeColor(Bitmap icon) {
        int w = icon.getWidth(), h = icon.getHeight();
        long r = 0, g = 0, bl = 0, n = 0;
        for (int i = 0; i < w; i++) for (int y : new int[] {0, h - 1}) {
            int p = icon.getPixel(i, y);
            r += Color.red(p); g += Color.green(p); bl += Color.blue(p); n++;
        }
        for (int j = 0; j < h; j++) for (int x : new int[] {0, w - 1}) {
            int p = icon.getPixel(x, j);
            r += Color.red(p); g += Color.green(p); bl += Color.blue(p); n++;
        }
        return n == 0 ? Color.BLACK : Color.rgb((int) (r / n), (int) (g / n), (int) (bl / n));
    }
}
