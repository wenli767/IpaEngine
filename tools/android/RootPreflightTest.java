// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Locale;

/** Read-only current/older/damaged guest-root fixtures. No root write allowed. */
public final class RootPreflightTest {
    private static byte[] CURRENT, ORIGINAL, XML, OWN_ONLY, BROKEN;

    private static void require(boolean yes) {
        if (!yes) throw new AssertionError("read-only root preflight assertion failed");
    }

    private static String hash(byte[] bytes) throws Exception {
        StringBuilder hex = new StringBuilder();
        for (byte b : MessageDigest.getInstance("SHA-256").digest(bytes))
            hex.append(String.format(Locale.ROOT, "%02x", b & 255));
        return hex.toString();
    }

    private static Path create() throws Exception {
        Path root = Files.createTempDirectory("ipa-root-preflight");
        Files.createDirectories(root.resolve("sbin"));
        Files.write(root.resolve("sbin/launchd"), new byte[]{1});
        Path jobs = root.resolve("System/Library/xpc");
        Files.createDirectories(jobs);
        Files.write(jobs.resolve("launchd.plist"), CURRENT);
        Path saves = root.resolve("private/var/mobile/Containers/Data/Application/test");
        Files.createDirectories(saves);
        Files.write(saves.resolve("data.txt"), new byte[]{11, 22, 33});
        Path prefs = root.resolve("private/var/mobile/Library/Preferences");
        Files.createDirectories(prefs);
        Files.write(prefs.resolve("com.apple.Settings.plist"), new byte[]{54, 56});
        Path apps = root.resolve("private/var/mobile/Containers/Bundle/Application/frenzy");
        Files.createDirectories(apps);
        Files.write(apps.resolve("Frenzy.app"), new byte[]{91, 23});
        return root;
    }

    private static void prepared(Path root, String version) throws Exception {
        Path jobs = root.resolve("System/Library/xpc");
        Files.write(jobs.resolve("launchd.plist.orig"), ORIGINAL);
        Files.write(jobs.resolve(".launchd.pruned"), (version + System.lineSeparator())
                .getBytes(StandardCharsets.US_ASCII));
        Files.write(jobs.resolve(".launchd.sha256"), (hash(CURRENT) + System.lineSeparator())
                .getBytes(StandardCharsets.US_ASCII));
    }

    private static java.util.Map<String, String> inventory(Path root) throws Exception {
        java.util.Map<String, String> copy = new java.util.TreeMap<>();
        try (java.util.stream.Stream<Path> stream = Files.walk(root)) {
            for (Path p : (Iterable<Path>) stream::iterator) {
                String key = root.relativize(p).toString();
                if (Files.isDirectory(p)) copy.put(key, "directory");
                else copy.put(key, java.util.Base64.getEncoder().encodeToString(Files.readAllBytes(p)));
            }
        }
        return copy;
    }

    private static void accepted(Path root) throws Exception {
        byte[] before = Files.readAllBytes(root.resolve("System/Library/xpc/launchd.plist"));
        byte[] save = Files.readAllBytes(root.resolve("private/var/mobile/Containers/Data/Application/test/data.txt"));
        java.util.Map<String, String> everything = inventory(root);
        RootPreflight.inspect(root.toFile());
        require(inventory(root).equals(everything));
        require(Arrays.equals(before, Files.readAllBytes(root.resolve("System/Library/xpc/launchd.plist"))));
        require(Arrays.equals(save, Files.readAllBytes(root.resolve("private/var/mobile/Containers/Data/Application/test/data.txt"))));
    }

    private static void rejected(Path root) throws Exception {
        java.util.Map<String, String> everything = inventory(root);
        try { RootPreflight.inspect(root.toFile()); }
        catch (IOException expected) {
            require(inventory(root).equals(everything));
            return;
        }
        throw new AssertionError("unsafe root was accepted");
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 19 && args[0].equals("--stamps")) {
            ORIGINAL = Files.readAllBytes(java.nio.file.Paths.get(args[1]));
            CURRENT = Files.readAllBytes(java.nio.file.Paths.get(args[2]));
            for (int i = 3; i < 11; ++i) {
                Path root = create();
                for (int index : new int[]{i, i + 8}) {
                    String stamp = new String(java.util.Base64.getDecoder().decode(args[index]),
                            StandardCharsets.US_ASCII);
                    require(stamp.endsWith("\n"));
                    prepared(root, stamp.substring(0, stamp.length() - 1));
                    accepted(root);
                    accepted(root);
                }
            }
            System.out.println("Both fwprep producers passed eight phone stamp variants and repeat preflight");
            return;
        }
        if (args.length != 5) throw new IllegalArgumentException("orig, current, XML, own-only, damaged");
        ORIGINAL = Files.readAllBytes(java.nio.file.Paths.get(args[0]));
        CURRENT = Files.readAllBytes(java.nio.file.Paths.get(args[1]));
        XML = Files.readAllBytes(java.nio.file.Paths.get(args[2]));
        OWN_ONLY = Files.readAllBytes(java.nio.file.Paths.get(args[3]));
        BROKEN = Files.readAllBytes(java.nio.file.Paths.get(args[4]));
        Path fresh = create();
        Files.write(fresh.resolve("System/Library/xpc/launchd.plist"), ORIGINAL);
        accepted(fresh); // first firmware boot: no existing fwprep migration
        Path current = create();
        prepared(current, "p1-2-v34");
        accepted(current);
        Path noapp = create();
        prepared(noapp, "p1-2-v34-noapp");
        accepted(noapp); // legacy marker
        Path xml = create();
        Files.write(xml.resolve("System/Library/xpc/launchd.plist"), XML);
        accepted(xml); // valid XML plist dictionary, no DTD network fetch
        Path noNative = create();
        prepared(noNative, "p1-2-v34");
        Files.write(noNative.resolve("System/Library/xpc/launchd.plist.orig"), OWN_ONLY);
        rejected(noNative); // real original requires native Apple launchd entries
        Path reusedUnknown = create();
        prepared(reusedUnknown, "p1-2-v99");
        rejected(reusedUnknown); // unknown prior migration, never overwrite
        Path damaged = create();
        prepared(damaged, "p1-2-v34");
        Files.write(damaged.resolve("System/Library/xpc/launchd.plist"), BROKEN);
        Files.write(damaged.resolve("System/Library/xpc/.launchd.sha256"),
                (hash(BROKEN) + System.lineSeparator()).getBytes(StandardCharsets.US_ASCII));
        rejected(damaged);
        Path partial = create();
        prepared(partial, "p1-2-v34");
        Files.delete(partial.resolve("System/Library/xpc/launchd.plist.orig"));
        rejected(partial);
        Path badCheck = create();
        prepared(badCheck, "p1-2-v34");
        Files.write(badCheck.resolve("System/Library/xpc/.launchd.sha256"),
                (String.format(Locale.ROOT, "%064d", 0) + System.lineSeparator()).getBytes(StandardCharsets.US_ASCII));
        rejected(badCheck);
        Path checksumOnly = create();
        Files.write(checksumOnly.resolve("System/Library/xpc/.launchd.sha256"),
                (hash(CURRENT) + System.lineSeparator()).getBytes(StandardCharsets.US_ASCII));
        rejected(checksumOnly);
        rejected(create()); // own jobs alone cannot be the firmware original
        // Exercise fwprep output after both upgrade and subsequent boots.
        for (String version : new String[]{"p1-2-v34-ipa1", "p1-2-v34-ipa1-noapp"}) {
            for (String extra : new String[]{"", "\napp-v8", "\napp-v8\nboard", "\napp-v8\nboard gestalt"}) {
                Path root = create();
                prepared(root, version + extra);
                accepted(root);
                accepted(root);
            }
        }
        Path invalid = create();
        prepared(invalid, "p1-2-v34-ipa1\napp-v8\nunknown");
        rejected(invalid);
        System.out.println("Valid binary/XML launchd: v0.3.18, noapp, native-job, "
                + "unknown, partial, malformed, checksum and full root-data preservation passed");
    }
}
