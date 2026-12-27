// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.Collections;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/** Test two independent lanes, attribution limits, privacy and bounded export. */
public final class PostTapTimelineTest {
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        String down = "wall_epoch_ms=1700000000000 monotonic_ms=5000 boot=1 host_forward_attempt=touch-down";
        String up = "wall_epoch_ms=1700000000060 monotonic_ms=5060 boot=1 host_forward_attempt=touch-up";
        String sensitive = "https://private.example.org/path?secret=123";
        String summary = PostTapTimeline.analyzeLines(Arrays.asList(down, up), Arrays.asList(
                "T 4000 exec 52 /private/var/mobile/Applications/AppProduction",
                "T 4800 swap 7",
                "  writev fd 2: Error Domain=NSURLErrorDomain Code=-1200 \"" + sensitive + "\"",
                "T 5150 look 52 -1 com.apple.mDNSResponder.reloaded",
                "T 5350 swap 5",
                "  writev fd 2: Unbalanced calls to begin/end appearance transitions for <AppProduction.LaunchPlaceholderViewController>."
        ), Arrays.asList(
                "PT wall_epoch_ms=1700000000150 lane=presentation event=frontboard-client-connected state=1 origin=ipa-board"
        ));
        require(summary.contains("relative_ms=-260 lane=network"), "missing pre-tap network warning");
        require(summary.contains("request-owner=unknown"), "error cannot prove app ownership");
        require(summary.contains("dns-service-lookup,owner=app-process"), "missing PID-attributed lookup");
        require(summary.contains("relative_ms=90 lane=presentation"), "missing time-aligned board event");
        require(summary.contains("UIKit-appearance-transition-warning"), "missing UIKit warning");
        require(!summary.contains("private.example.org") && !summary.contains("secret=123"),
                "sensitive network data escaped into report");
        require(!summary.contains("/private/var/mobile/Applications"),
                "guest executable path escaped into report");
        require(summary.contains("internal_UIKit_navigation=unobservable"),
                "app-internal visibility limitation missing");

        File home = Files.createTempDirectory("posttap-timeline-test").toFile();
        File dir = new File(home, "experimental-logs");
        File boardDir = new File(home, "root/private/var/tmp");
        require(dir.mkdirs() && boardDir.mkdirs(), "test directories");
        File markers = new File(dir, "frozen.events");
        Files.write(markers.toPath(), (down + "\n" + up + "\n").getBytes(StandardCharsets.US_ASCII));
        Files.write(new File(boardDir, "ipa-board-posttap.log").toPath(),
                "PT wall_epoch_ms=1700000000150 lane=presentation event=frontboard-client-connected state=1 origin=ipa-board\n"
                        .getBytes(StandardCharsets.US_ASCII));
        File tail = new File(dir, "frozen.tail");
        byte[] zeroes = new byte[2 * 1024 * 1024];
        Files.write(tail.toPath(), zeroes); // A binary line must not consume huge memory.
        ByteArrayOutputStream result = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(result)) {
            PostTapTimeline.writeZip(zip, home, markers, tail, zeroes.length, 48L << 20);
        }
        boolean included = false;
        try (ZipInputStream zip = new ZipInputStream(new ByteArrayInputStream(result.toByteArray()))) {
            ZipEntry entry;
            while ((entry = zip.getNextEntry()) != null) {
                if ("experimental/post-tap-timeline.txt".equals(entry.getName())) {
                    byte[] output = zip.readAllBytes();
                    included = output.length < 24576
                            && new String(output, StandardCharsets.UTF_8)
                            .contains("frontboard-client-connected");
                }
            }
        }
        require(included, "bounded ZIP report missing");
        require(PostTapTimeline.analyzeLines(Collections.emptyList(),
                Collections.singletonList("T 1 start 1"), Collections.emptyList())
                .contains("first_host_touch_up=unavailable"), "missing absence indicator");
        System.out.println("Post-tap two-lane bounded diagnostic: PASS");
    }
}
