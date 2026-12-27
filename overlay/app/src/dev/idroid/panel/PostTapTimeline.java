// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * Small, privacy-filtered, two-lane diagnosis from the existing bounded trace.
 * Never exports raw URLs, hostnames, request data, input positions or log lines.
 * A shell scene event cannot prove an in-app view-controller transition.
 */
final class PostTapTimeline {
    private static final long BEFORE_MS = 12000, AFTER_MS = 15000;
    private static final int MAX_EVENTS = 56, MAX_BOARD_BYTES = 32768;
    private static final Pattern TOUCH = Pattern.compile(
            "wall_epoch_ms=(\\d+) monotonic_ms=(\\d+).*host_forward_attempt=touch-(up|down)");
    private static final Pattern TIME = Pattern.compile("^T (\\d+) (.*)");
    private static final Pattern EXEC = Pattern.compile("^exec (\\d+) (.*)");
    private static final Pattern EXIT = Pattern.compile("^exit (\\d+) (.*)");
    private static final Pattern LOOK = Pattern.compile("^look (\\d+) (-?\\d+) (.*)");
    private static final Pattern ERROR = Pattern.compile("NSURLErrorDomain Code=(-?\\d+)");
    private static final Pattern BOARD = Pattern.compile(
            "PT wall_epoch_ms=(\\d+) lane=presentation event=([a-z-]+) state=(-?\\d+) origin=ipa-board");
    private PostTapTimeline() { }

    private static final class Event {
        final long when;
        final String lane, what, source, certainty;
        Event(long when, String lane, String what, String source, String certainty) {
            this.when = when;
            this.lane = lane;
            this.what = what;
            this.source = source;
            this.certainty = certainty;
        }
    }

    private static final class Analyzer {
        long tapMono = -1, tapWall = -1, previousGuestTime = -1;
        String appPid = "";
        final Map<String, String> processNames = new HashMap<>();
        final List<Event> events = new ArrayList<>();
        boolean boardSeen, guestSeen;
        int rawErrors;

        void host(String line) {
            Matcher m = TOUCH.matcher(line);
            if (!m.find()) return;
            long wall = Long.parseLong(m.group(1));
            long mono = Long.parseLong(m.group(2));
            if ("up".equals(m.group(3)) && tapMono < 0) {
                tapMono = mono;
                tapWall = wall;
            }
        }

        void add(long time, String lane, String what, String source, String certainty) {
            if (tapMono < 0 || time < tapMono - BEFORE_MS || time > tapMono + AFTER_MS) return;
            if (events.size() < MAX_EVENTS * 3)
                events.add(new Event(time, lane, what, source, certainty));
        }

        void guest(String line) {
            guestSeen = true;
            Matcher t = TIME.matcher(line);
            if (t.find()) {
                long ms = Long.parseLong(t.group(1));
                previousGuestTime = ms;
                String details = t.group(2);
                Matcher exec = EXEC.matcher(details);
                if (exec.find()) {
                    String pid = exec.group(1);
                    // Only a basename classification; never include paths in the export.
                    String pathname = exec.group(2);
                    String basename = pathname.substring(pathname.lastIndexOf('/') + 1);
                    processNames.put(pid, basename);
                    if ("AppProduction".equals(basename)) {
                        appPid = pid;
                        add(ms, "process", "AppProduction-executed", "guest-T", "observed");
                    }
                }
                Matcher exit = EXIT.matcher(details);
                if (exit.find() && exit.group(1).equals(appPid))
                    add(ms, "process", "AppProduction-exited", "guest-T", "observed");
                Matcher look = LOOK.matcher(details);
                if (look.find()) {
                    String service = look.group(3);
                    String kind = null;
                    if (service.contains("mDNSResponder")) kind = "dns-service-lookup";
                    else if (service.contains("nsurlsession")) kind = "urlsession-service-lookup";
                    else if (service.contains("trustd")) kind = "trust-service-lookup";
                    else if (service.contains("hapticd")) kind = "haptic-service-lookup";
                    if (kind != null) {
                        String owner = "AppProduction".equals(processNames.get(look.group(1)))
                                ? "app-process" : "other-or-unattributed-process";
                        add(ms, kind.equals("haptic-service-lookup") ? "process" : "network",
                                kind + ",owner=" + owner, "guest-T", "lookup-only-not-request-result");
                    }
                }
                return;
            }
            if (previousGuestTime < 0) return;
            Matcher err = ERROR.matcher(line);
            if (err.find()) {
                rawErrors++;
                String code = err.group(1);
                String kind = "-1200".equals(code) ? "tls-trust" :
                        "-1004".equals(code) ? "cannot-connect" : "other";
                add(previousGuestTime, "network", "NSURLErrorDomain-code=" + code
                        + ",category=" + kind + ",request-owner=unknown",
                        "guest-printed-error", "approx-log-order-not-request-timestamp");
            }
            if (line.contains("Unbalanced calls to begin/end appearance transitions"))
                add(previousGuestTime, "presentation",
                        "UIKit-appearance-transition-warning,app-name-in-message="
                                + line.contains("AppProduction"),
                        "guest-printed-warning", "approx-log-order-not-callback-timestamp");
        }

        void board(String line) {
            Matcher m = BOARD.matcher(line);
            if (!m.find() || tapMono < 0) return;
            boardSeen = true;
            long wall = Long.parseLong(m.group(1));
            // Both APIs use wall epoch time. Conversion is only an estimate until
            // measured against a reliable common clock on the device.
            long when = tapMono + (wall - tapWall);
            add(when, "presentation", m.group(2) + ",state=" + m.group(3)
                    + ",in-app-navigation=unobserved",
                    "ipa-board", "board-wall-clock-alignment-estimated");
        }

        String report() {
            StringBuilder out = new StringBuilder(12000);
            out.append("posttap_timeline=v0.2.3\n");
            out.append("capture=bounded existing guest tail + host input + optional ipa-board scene events\n");
            out.append("input=Android host forwarding attempt; owner reports visual response and haptic\n");
            out.append("app_Continue_handler=unobserved\n");
            out.append("internal_UIKit_navigation=unobservable_from_FrontBoard_scene_state\n");
            out.append("network_request_success_completion=not_observable_from_available_runtime_log\n");
            out.append("network_request_attribution=only explicit AppProduction PID mappings; printed errors unattributed\n");
            out.append("timestamps=guest T exact, printed guest lines approximate (preceding T only), board wall alignment estimated\n");
            out.append("no_event=not proof of no event, request, or internal screen transition\n");
            out.append("guest_tail_scanned=").append(guestSeen).append('\n');
            out.append("board_markers_seen=").append(boardSeen).append('\n');
            out.append("raw_network_errors_seen=").append(rawErrors).append('\n');
            if (tapMono < 0) {
                out.append("first_host_touch_up=unavailable; cannot correlate lanes\n");
                return out.toString();
            }
            out.append("first_host_touch_up_monotonic_ms=").append(tapMono).append('\n');
            out.append("first_host_touch_up_wall_epoch_ms=").append(tapWall).append('\n');
            out.append("timeline_window_ms=-12000..+15000 relative to first touch-up\n");
            events.sort(Comparator.comparingLong(e -> e.when));
            int count = 0;
            for (Event e : events) {
                if (++count > MAX_EVENTS) break;
                out.append("relative_ms=").append(e.when - tapMono)
                   .append(" lane=").append(e.lane)
                   .append(" event=").append(e.what)
                   .append(" source=").append(e.source)
                   .append(" confidence=").append(e.certainty).append('\n');
            }
            out.append("events_reported=").append(Math.min(count, MAX_EVENTS)).append('\n');
            out.append("next=if no app-attributed post-tap failure, report this observability boundary; do not patch on timing alone\n");
            return out.toString();
        }
    }

    /** Pure-Java entry point for focused synthetic classification tests. */
    static String analyzeLines(Iterable<String> host, Iterable<String> guest, Iterable<String> board) {
        Analyzer a = new Analyzer();
        for (String s : host) a.host(s);
        for (String s : guest) a.guest(s);
        for (String s : board) a.board(s);
        return a.report();
    }

    /** Scans at most the already retained 48 MiB guest tail, without holding it in memory. */
    private static void guestTail(Analyzer a, File file, long total, long cap) throws IOException {
        if (!file.isFile()) return;
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            long size = Math.min(in.length(), cap);
            long start = total > cap ? total % cap : 0;
            if (start <= 0 || start >= size) {
                range(a, in, 0, size, false);
            } else {
                // Skip lines split at the circular buffer seam; never guess their content.
                range(a, in, start, size, true);
                range(a, in, 0, start, true);
            }
        }
    }

    private static void range(Analyzer a, RandomAccessFile in, long from, long to,
                              boolean skipFirstPartialLine) throws IOException {
        // Guest output can contain arbitrarily long binary/no-newline records.
        // Read in chunks and discard lines over 2048 bytes instead of allocating
        // a potentially 48 MiB String while exporting on a phone.
        in.seek(from);
        long left = to - from;
        byte[] buffer = new byte[8192];
        StringBuilder line = new StringBuilder(256);
        boolean skip = skipFirstPartialLine, oversized = false;
        while (left > 0) {
            int n = in.read(buffer, 0, (int)Math.min(buffer.length, left));
            if (n < 0) break;
            left -= n;
            for (int i = 0; i < n; i++) {
                int b = buffer[i] & 255;
                if (b == 10) {
                    if (!skip && !oversized) a.guest(line.toString());
                    skip = false;
                    oversized = false;
                    line.setLength(0);
                } else if (!skip && !oversized) {
                    if (b == 0 || line.length() >= 2048) {
                        oversized = true;
                        line.setLength(0);
                    } else if (b != 13) {
                        line.append((char)b);
                    }
                }
            }
        }
        // Discard any incomplete final line; the circular tail may be split.
    }

    static void writeZip(ZipOutputStream zip, File home, File host, File tail,
                         long total, long cap) throws IOException {
        if (!host.isFile()) return;
        Analyzer a = new Analyzer();
        long hostSize = host.length();
        if (hostSize > 65536) return; // corrupted or unbounded input cannot exhaust memory
        for (String s : Files.readAllLines(host.toPath(), StandardCharsets.US_ASCII)) a.host(s);
        guestTail(a, tail, total, cap);
        File board = new File(home, "root/private/var/tmp/ipa-board-posttap.log");
        if (board.isFile() && board.length() <= MAX_BOARD_BYTES)
            for (String s : Files.readAllLines(board.toPath(), StandardCharsets.US_ASCII)) a.board(s);
        byte[] report = a.report().getBytes(StandardCharsets.UTF_8);
        if (report.length > 24576) throw new IOException("Post-tap summary exceeded cap");
        zip.putNextEntry(new ZipEntry("experimental/post-tap-timeline.txt"));
        zip.write(report);
        zip.closeEntry();
    }
}
