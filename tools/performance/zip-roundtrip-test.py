#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Actual native ring emitter -> production Java ZIP exporter -> offline parser.
The Java lifecycle methods and ZIP writer are extracted verbatim at test time,
using host-only Android/native bindings; no APK or parallel recorder is built.
"""
import io
import json
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/performance"))
from assessment_test import AssessmentTest
from assessment import assess_session, read_export

source = (ROOT / "overlay/app/src/dev/idroid/panel/PerformanceCapture.java").read_text()
share = (ROOT / "overlay/app/src/dev/idroid/panel/LogShare.java").read_text()
if "PerformanceCapture.append(c, out)" not in share or (
        'export(current, "performance-current.jsonl", out)' not in source):
    raise SystemExit("Real Share logs → current performance ZIP contract changed")

# Require the exact production method bodies, not a handwritten model.
def method(signature):
    start = source.index(signature)
    head = source.index("{", start)
    depth, quote, escaped = 0, False, False
    for pos in range(head, len(source)):
        ch = source[pos]
        if quote:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                quote = False
            continue
        if ch == '"':
            quote = True
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start:pos + 1]
    raise AssertionError("Unterminated production Java method: " + signature)

signatures = [
    "static boolean selected(Context c)",
    "static void select(Context c, boolean enabled)",
    "static boolean effective()",
    "static boolean nextTinyTownOpens(Context c)",
    "static synchronized boolean markTinyTown(Context c)",
    "private static File directory(Context c)",
    "private static void activeToken(Context c, long token)",
    "static synchronized void start(Context c)",
    "static synchronized void reattach(Context c)",
    "private static boolean attach(Context c, File current, long token, int event)",
    "static synchronized void stop(int reason)",
    "static synchronized void enroll(ProcessBuilder process)",
    "static long token()",
    "static long now()",
    "static void mark(int event, long source, long a, long b, long c)",
    "static void duration(long token, int event, long start, long source, long a, long b, long c)",
    "private static synchronized RandomAccessFile snapshot(Context c)",
    "private static RandomAccessFile snapshot(File file)",
    "static void append(Context c, ZipOutputStream out)",
    "private static void line(java.io.OutputStream out, String value)",
    "private static void export(RandomAccessFile in, String name, ZipOutputStream out)",
    "private static boolean validEvent(int partition, long event)",
]
parts = [method(name).replace("android.content.SharedPreferences", "Prefs")
         for name in signatures]
decls = []
for starts in (
    "private static final String PREF",
    "private static final String CURRENT",
    "private static final int HEADER",
    "private static final int[] SLOTS_V1",
    "private static final int[] SLOTS =",
    "private static final long SIZE_V1",
    "private static final long SIZE =",
    "private static final long MAGIC_V1",
    "private static final long MAGIC_V2",
    "private static final long MAGIC =",
):
    matching = [line.strip() for line in source.splitlines()
                if line.strip().startswith(starts)]
    if len(matching) != 1:
        raise AssertionError("Recorder layout contract changed: " + starts)
    decls.extend(matching)
begin = source.index("    static final int BOOT =")
end = source.index(";", begin)
decls.append(source[begin:end + 1])
testclass = r"""package dev.idroid.panel;
import java.io.*;
import java.nio.*;
import java.nio.file.*;
import java.nio.charset.*;
import java.util.*;
import java.util.zip.*;
final class PerformanceCapture {
""" + "\n".join(decls) + r"""
    private static final boolean NATIVE = true;
    private static volatile long boot;
    private static File file;
    private static Context recorderApp;
    private static Thread sampler;
    static final java.util.List<String> events = new java.util.ArrayList<>();
    private static boolean bind(String path, long token) {
        if (path == null) return true;
        try (RandomAccessFile in = new RandomAccessFile(path, "r")) {
            byte[] h = new byte[16];
            in.readFully(h);
            ByteBuffer b = ByteBuffer.wrap(h).order(ByteOrder.LITTLE_ENDIAN);
            return in.length() == SIZE && b.getLong(0) == MAGIC && b.getLong(8) == token;
        } catch (IOException e) { return false; }
    }
    private static void record(long token, int event, long begin, long end,
                               long source, long a, long b, long c) {
        events.add(event + ":" + a + ":" + b);
    }
    private static void sampleLoop(Context c, long token) { }
""" + "\n".join(parts) + r"""
}
final class Os { static long sysconf(int key) { return 100; } }
final class OsConstants { static final int _SC_CLK_TCK = 1; }
final class Context {
    static final int MODE_PRIVATE = 0;
    private final File files;
    private final Prefs prefs = new Prefs();
    Context(File files) { this.files = files; }
    File getFilesDir() { return files; }
    Context getApplicationContext() { return this; }
    Prefs getSharedPreferences(String ignored, int mode) { return prefs; }
}
final class Prefs {
    private final Map<String, Object> data = new HashMap<>();
    boolean getBoolean(String k, boolean def) {
        return data.containsKey(k) ? (Boolean) data.get(k) : def;
    }
    long getLong(String k, long def) {
        return data.containsKey(k) ? (Long) data.get(k) : def;
    }
    Editor edit() { return new Editor(); }
    final class Editor {
        private final Map<String, Object> update = new HashMap<>();
        private final Set<String> deleted = new HashSet<>();
        Editor putBoolean(String k, boolean v) { update.put(k, v); return this; }
        Editor putLong(String k, long v) { update.put(k, v); return this; }
        Editor remove(String k) { deleted.add(k); return this; }
        boolean commit() {
            for (String k : deleted) data.remove(k);
            data.putAll(update);
            return true;
        }
        void apply() { commit(); }
    }
}
"""
runner = r"""package dev.idroid.panel;
import java.io.*;
import java.lang.reflect.*;
import java.nio.file.*;
import java.nio.charset.*;
import java.util.zip.*;
public final class RoundTrip {
    static void check(boolean yes, String failure) {
        if (!yes) throw new AssertionError(failure);
    }
    public static void main(String[] args) throws Exception {
        File dir = new File(args[0]);
        Context c = new Context(dir);
        PerformanceCapture.start(c);
        check(!PerformanceCapture.effective(), "opt-in OFF started recording");
        PerformanceCapture.select(c, true);
        PerformanceCapture.start(c);
        long token = PerformanceCapture.token();
        check(token != 0, "selected boot did not allocate recorder");
        check(PerformanceCapture.nextTinyTownOpens(c), "first manual marker not Opening");
        check(PerformanceCapture.markTinyTown(c), "Opening marker failed");
        check(!PerformanceCapture.nextTinyTownOpens(c), "next marker not Playable");
        check(PerformanceCapture.markTinyTown(c), "Playable marker failed");
        check(PerformanceCapture.events.contains("12:1:1") &&
              PerformanceCapture.events.contains("12:2:1"), "manual marker values changed");
        ProcessBuilder guest = new ProcessBuilder("true");
        PerformanceCapture.enroll(guest);
        check(Long.toString(token).equals(guest.environment().get("IPA_PERF_BOOT")),
              "guest enrollment lost same-boot token");

        // Simulate Android process death without Guest shutdown: ring still exists.
        Field boot = PerformanceCapture.class.getDeclaredField("boot");
        boot.setAccessible(true);
        boot.setLong(null, 0);
        PerformanceCapture.reattach(c);
        check(PerformanceCapture.token() == token && PerformanceCapture.nextTinyTownOpens(c),
              "surviving guest did not reattach to original boot and next Opening marker");
        PerformanceCapture.stop(PerformanceCapture.STOP);
        check(!PerformanceCapture.effective(), "stop left recorder active");
        PerformanceCapture.reattach(c);
        check(!PerformanceCapture.effective(), "stopped boot reattached unexpectedly");
        PerformanceCapture.select(c, false);
        PerformanceCapture.start(c);
        check(!PerformanceCapture.effective() && !PerformanceCapture.markTinyTown(c),
              "opt-in OFF did not suppress manual recording");

        // Same real production append()/export()/event filtering; only Android
        // system calls/native binder were host-stubbed. The ring was emitted
        // using the project's actual ipa_perf_write in the C++ fixture.
        PerformanceCapture.select(c, true);
        File target = new File(dir, "performance/current.bin");
        Files.copy(Paths.get(args[1]), target.toPath(), StandardCopyOption.REPLACE_EXISTING);
        // Selected after a stopped/unrecorded boot must not export the old file.
        ByteArrayOutputStream stale = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(stale)) {
            PerformanceCapture.append(c, zip);
        }
        try (ZipInputStream zip = new ZipInputStream(new ByteArrayInputStream(stale.toByteArray()))) {
            check(zip.getNextEntry() == null, "detached stale ring exported");
        }
        PerformanceCapture.start(c);
        Files.copy(Paths.get(args[1]), target.toPath(), StandardCopyOption.REPLACE_EXISTING);
        ByteArrayOutputStream wrong = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(wrong)) {
            PerformanceCapture.append(c, zip);
        }
        try (ZipInputStream zip = new ZipInputStream(new ByteArrayInputStream(wrong.toByteArray()))) {
            check(zip.getNextEntry() == null, "wrong-boot ring exported");
        }
        PerformanceCapture.stop(PerformanceCapture.STOP);
        // Reattach the actual emitted fixture under its correct active identity.
        c.getSharedPreferences("performance_capture", Context.MODE_PRIVATE).edit().putLong("active", 99).commit();
        PerformanceCapture.reattach(c);
        check(PerformanceCapture.token() == 99, "fixture boot failed to reattach");
        try (ZipOutputStream zip = new ZipOutputStream(new FileOutputStream(args[2]))) {
            PerformanceCapture.append(c, zip);
            zip.putNextEntry(new ZipEntry("device.txt"));
            zip.write(Files.readAllBytes(Paths.get(args[3])));
            zip.closeEntry();
        }
        System.out.println("Real Java opt-in/start/marker/reattach/stop/export contracts passed");
    }
}
"""

wire, status = AssessmentTest().fixture()
rows = [json.loads(x) for x in wire.decode().splitlines()]
events = [r for r in rows if isinstance(r, list)]
tabular = "\n".join(" ".join(str(r[i]) for i in (0, 2, 3, 4, 5, 6, 7, 8))
                    for r in events) + "\n"
with tempfile.TemporaryDirectory(prefix="ipa-performance-roundtrip-") as temp:
    out = Path(temp)
    binary, archive, status_file = (out / "ring.bin", out / "logs.zip", out / "device.txt")
    status_file.write_text(status)
    kernel = ROOT / "overlay/kernel"
    ipc = (kernel / "ipc.cpp").read_text()
    iokit = (kernel / "iokit.cpp").read_text()
    (out / "production-probes.inc").write_text(
        ipc[ipc.index("void diagnostic_message("):ipc.index("void destroy_msg(", ipc.index("void diagnostic_message("))]
        + iokit[iokit.index("void diagnostic_swap("):iokit.index("// How long a swap waits")])
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-pthread", "-I" + str(kernel), "-I" + temp, "-I" + str(ROOT / "overlay/gpu/host"),
                    str(ROOT / "tools/performance/zip-roundtrip-emitter.cpp"),
                    "-o", str(out / "emitter")], check=True)
    subprocess.run([str(out / "emitter"), str(binary)],
                   input=tabular, text=True, check=True, timeout=30)
    (out / "PerformanceCapture.java").write_text(testclass)
    (out / "RoundTrip.java").write_text(runner)
    # Only the Android diagnostic-logging class needs a compile-time stub;
    # the original selected/start/attach/append/export method bodies are intact.
    log_stub = out / "android/util/Log.java"
    log_stub.parent.mkdir(parents=True)
    log_stub.write_text('package android.util; public final class Log { '
                        'public static int w(String tag, String message) { return 0; } }')
    subprocess.run(["javac", "--release", "8", "-d", temp,
                    str(out / "PerformanceCapture.java"), str(out / "RoundTrip.java"),
                    str(log_stub)], check=True)
    subprocess.run(["java", "-cp", temp, "dev.idroid.panel.RoundTrip",
                    temp, str(binary), str(archive), str(status_file)],
                   check=True, timeout=45)
    with zipfile.ZipFile(archive) as zip:
        names = zip.namelist()
        assert names.count("performance-current.jsonl") == 1, names
        assert "performance-previous.jsonl" not in names
        session, read_status = read_export(zip)
        assert read_status == status
    outcome = assess_session(session, read_status)
    assert outcome["recorder"]["source"]["boot_join_verified"], outcome["recorder"]
    assert outcome["domains"]["loading"]["observed_complete_ipc_chains"] == 2
    compiler = next(t for t in outcome["domains"]["loading"]["transactions"] if t["service"] == 320)
    assert compiler["compiler_message_token"] and compiler["within_manual_loading_window"]
    assert outcome["domains"]["audio"]["joined_connections"] == 1
    assert outcome["domains"]["audio"]["no_client_discard_verified_bytes"] == 384
    speaker = outcome["domains"]["audio"]["no_client_incidents"][0]["speaker"]
    assert any(r[2] == 101 and r[5] == speaker and r[7] == 384 for r in session[1])
    assert any(r[2] == 112 and r[5] == speaker and r[7] for r in session[1])
    assert outcome["domains"]["gameplay"]["fully_joined_swap_count"] == 2
    assert any(s["guest_owner"] == 310 and s["joined"] and s["attempt"] == 2
               for s in outcome["domains"]["gameplay"]["swaps"])
    print("Production native writer -> Java Share ZIP -> offline 3-domain assessment passed")
