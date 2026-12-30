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
    private static final byte[] PLIST = "bplist00LaunchDaemons fixture".getBytes(StandardCharsets.US_ASCII);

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
        Files.write(jobs.resolve("launchd.plist"), PLIST);
        Path saves = root.resolve("private/var/mobile/Containers/Data/Application/test");
        Files.createDirectories(saves);
        Files.write(saves.resolve("data.txt"), new byte[]{11, 22, 33});
        return root;
    }

    private static void prepared(Path root, String version) throws Exception {
        Path jobs = root.resolve("System/Library/xpc");
        Files.write(jobs.resolve("launchd.plist.orig"), PLIST);
        Files.write(jobs.resolve(".launchd.pruned"), (version + System.lineSeparator())
                .getBytes(StandardCharsets.US_ASCII));
        Files.write(jobs.resolve(".launchd.sha256"), (hash(PLIST) + System.lineSeparator())
                .getBytes(StandardCharsets.US_ASCII));
    }

    private static void accepted(Path root) throws Exception {
        byte[] before = Files.readAllBytes(root.resolve("System/Library/xpc/launchd.plist"));
        byte[] save = Files.readAllBytes(root.resolve("private/var/mobile/Containers/Data/Application/test/data.txt"));
        RootPreflight.inspect(root.toFile());
        require(Arrays.equals(before, Files.readAllBytes(root.resolve("System/Library/xpc/launchd.plist"))));
        require(Arrays.equals(save, Files.readAllBytes(root.resolve("private/var/mobile/Containers/Data/Application/test/data.txt"))));
    }

    private static void rejected(Path root) throws Exception {
        try { RootPreflight.inspect(root.toFile()); }
        catch (IOException expected) { return; }
        throw new AssertionError("unsafe root was accepted");
    }

    public static void main(String[] args) throws Exception {
        Path fresh = create();
        accepted(fresh); // first firmware boot: no existing fwprep migration
        Path current = create();
        prepared(current, "p1-2-v34");
        accepted(current);
        Path noapp = create();
        prepared(noapp, "p1-2-v34-noapp");
        accepted(noapp); // known earlier jobs/cache with missing App cryptex
        Path reusedUnknown = create();
        prepared(reusedUnknown, "p1-2-v99");
        rejected(reusedUnknown); // unknown prior migration, never overwrite
        Path damaged = create();
        prepared(damaged, "p1-2-v34");
        Files.write(damaged.resolve("System/Library/xpc/launchd.plist"), "broken".getBytes(StandardCharsets.US_ASCII));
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
        System.out.println("Read-only fresh/current/known-old/partial/unknown root fixtures passed");
    }
}
