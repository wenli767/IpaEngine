// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * Read-only gate before a boot mutates the existing iOS root.
 * Rejects incomplete firmware/job roots instead of trying to repair them by
 * reinstalling iOS or deleting app data.
 */
final class GuestRootPreflight {
    private GuestRootPreflight() {}

    static void verify(File root) {
        if (!root.isDirectory() || Files.isSymbolicLink(root.toPath()))
            throw new IllegalStateException("iOS root is absent or not a directory");
        File version = new File(root, "System/Library/CoreServices/SystemVersion.plist");
        if (!version.isFile() || version.length() == 0)
            throw new IllegalStateException("iOS SystemVersion.plist is missing or empty");
        File xpc = new File(root, "System/Library/xpc");
        File jobs = new File(xpc, "launchd.plist");
        File original = new File(xpc, "launchd.plist.orig");
        if ((!jobs.isFile() || jobs.length() == 0)
                && (!original.isFile() || original.length() == 0))
            throw new IllegalStateException("iOS launchd job source is missing or incomplete");
        File marker = new File(root.getParentFile(), "store.source");
        if (marker.exists()) {
            if (!marker.isFile() || marker.length() > 4096)
                throw new IllegalStateException("iOS lazy-store source metadata is invalid");
            try {
                String source = new String(Files.readAllBytes(marker.toPath()),
                        StandardCharsets.UTF_8).trim();
                if (source.isEmpty() || source.indexOf('\n') >= 0 || source.indexOf('\r') >= 0)
                    throw new IllegalStateException("iOS lazy-store source metadata is incomplete");
            } catch (IOException e) {
                throw new IllegalStateException("Cannot read iOS lazy-store metadata", e);
            }
        }
    }
}
