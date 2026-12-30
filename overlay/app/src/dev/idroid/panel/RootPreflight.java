// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;

/**
 * Read-only safety preflight for a previously installed PHONE root.
 * Do not attempt a migration, repair, deletion or any fwprep job here.
 * Unknown prior job versions or partial state require an explicit owner decision.
 */
final class RootPreflight {
    private static final int MAX_PLIST = 8 * 1024 * 1024;
    private RootPreflight() { }

    private static boolean present(File file) {
        return Files.isRegularFile(file.toPath(), LinkOption.NOFOLLOW_LINKS)
                && file.length() > 8 && file.length() <= MAX_PLIST;
    }

    private static byte[] bounded(File file) throws IOException {
        if (!present(file)) throw new IOException("Missing, linked or implausible root file: " + file.getName());
        return Files.readAllBytes(file.toPath());
    }

    private static boolean plist(byte[] bytes, boolean original) {
        return LaunchdPlistCheck.valid(bytes, original);
    }

    private static String sha256(byte[] bytes) {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(bytes);
            StringBuilder hex = new StringBuilder(64);
            for (byte b : digest) hex.append(String.format(java.util.Locale.ROOT, "%02x", b & 255));
            return hex.toString();
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    // fwprep launchdPruneStamp + appModeStamp for phone roots. Exact
    // historical forms only. Unknown versions require inspection.
    private static boolean knownStamp(String stamp) {
        if (stamp.equals("p1-2-v34\n") || stamp.equals("p1-2-v34-noapp\n")) return true;
        for (String base : new String[]{"p1-2-v34-ipa1\n", "p1-2-v34-ipa1-noapp\n"}) {
            if (!stamp.startsWith(base)) continue;
            String mode = stamp.substring(base.length());
            return mode.isEmpty() || mode.equals("app-v8\n") || mode.equals("app-v8\nboard\n")
                    || mode.equals("app-v8\nboard gestalt\n");
        }
        return false;
    }

    static void inspect(File root) throws IOException {
        Path dir = root.toPath();
        if (!Files.isDirectory(dir, LinkOption.NOFOLLOW_LINKS)
                || !new File(root, "sbin/launchd").exists())
            throw new IOException("Firmware root is missing or not a regular directory");
        File xpc = new File(root, "System/Library/xpc");
        if (!Files.isDirectory(xpc.toPath(), LinkOption.NOFOLLOW_LINKS))
            throw new IOException("Missing launchd directory");
        File active = new File(xpc, "launchd.plist");
        File original = new File(xpc, "launchd.plist.orig");
        File stamp = new File(xpc, ".launchd.pruned");
        File checksum = new File(xpc, ".launchd.sha256");
        byte[] current = bounded(active);

        boolean hasOriginal = Files.exists(original.toPath(), LinkOption.NOFOLLOW_LINKS);
        boolean hasStamp = Files.exists(stamp.toPath(), LinkOption.NOFOLLOW_LINKS);
        boolean hasChecksum = Files.exists(checksum.toPath(), LinkOption.NOFOLLOW_LINKS);
        // Without .orig, fwprep would preserve the live table as its
        // firmware source. A matching checksum alone cannot establish that.
        if (!plist(current, !hasOriginal))
            throw new IOException("Missing usable launchd jobs or native firmware source");
        if (hasStamp && !hasOriginal)
            throw new IOException("Existing pruned jobs have no launchd.plist.orig; refusing rewrite");
        if (hasOriginal && !plist(bounded(original), true))
            throw new IOException("Saved original launchd jobs are incomplete");
        if (hasOriginal != hasStamp)
            throw new IOException("Partial or unknown launchd jobs migration state");
        if (hasStamp) {
            if (!Files.isRegularFile(stamp.toPath(), LinkOption.NOFOLLOW_LINKS)
                    || stamp.length() > 64 || stamp.length() == 0)
                throw new IOException("Invalid launchd job stamp");
            String version = new String(Files.readAllBytes(stamp.toPath()), StandardCharsets.US_ASCII);
            if (!knownStamp(version))
                throw new IOException("Unknown prior launchd job version: do not migrate automatically");
            if (!hasChecksum)
                throw new IOException("Pruned launchd jobs lack an integrity marker");
        }
        if (hasChecksum) {
            if (!Files.isRegularFile(checksum.toPath(), LinkOption.NOFOLLOW_LINKS)
                    || checksum.length() != 65)
                throw new IOException("Invalid launchd jobs checksum metadata");
            String digest = new String(Files.readAllBytes(checksum.toPath()), StandardCharsets.US_ASCII);
            if (!digest.equals(sha256(current) + "\n"))
                throw new IOException("Launchd job cache checksum mismatch; unsafe to overwrite");
        }
    }
}
