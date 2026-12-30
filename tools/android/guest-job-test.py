#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile and exercise the *production* GuestFiles.daemonJobs method on a host JVM."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
src = (root / "overlay/app/src/dev/idroid/panel/GuestFiles.java").read_text()
start = src.index("    private static void daemonJobs(")
begin = src.index("{", start)
level = 1
end = begin + 1
while level:
    if src[end] == "{":
        level += 1
    elif src[end] == "}":
        level -= 1
    end += 1
method = src[start:end]
if ("throws IOException" not in method or "throw new IOException" not in method
        or "BootWait.exited(p, 30)" not in method):
    raise SystemExit("Production daemonJobs no longer has checked lifecycle semantics")
kernel = (root / "overlay/app/src/dev/idroid/panel/Kernel.java").read_text()
worker = kernel.index("java.util.concurrent.atomic.AtomicReference<Exception> prepFailure")
gate = kernel.index("if (prepFailure.get() != null)")
launch = kernel.index("process = launcher.start()")
if not worker < gate < launch or "return State.FAILED;" not in kernel[gate:launch]:
    raise SystemExit("Async guest-prep failure is not joined before launching iOS")
stub = """package dev.idroid.panel;
import java.io.*;
import java.util.*;
final class GuestFiles {
""" + method + """
}
final class Context {
    final ApplicationInfo info = new ApplicationInfo();
    Device device = Device.PHONE;
    ApplicationInfo getApplicationInfo() { return info; }
}
final class ApplicationInfo { String nativeLibraryDir; }
enum Device { PHONE, MAC;
    static Device current(Context c) { return c.device; }
}
"""
with tempfile.TemporaryDirectory(prefix="ipa-v18-job-") as directory:
    p = Path(directory)
    (p / "GuestFiles.java").write_text(stub)
    subprocess.run([
        "javac", "--release", "8", "-d", directory,
        str(p / "GuestFiles.java"),
        str(root / "tools/android/GuestJobTest.java"),
        str(root / "out/tree/app/src/dev/idroid/panel/BootWait.java")
    ], check=True)
    subprocess.run(["java", "-cp", directory, "dev.idroid.panel.GuestJobTest"],
                   check=True, timeout=35)

# Execute both actual stamp producers. Only the phone filesystem predicates
# are stubbed. Feed their output to the production Java reader twice.
import re
import plistlib
with tempfile.TemporaryDirectory(prefix="ipa-stamps-") as directory:
    p = Path(directory)
    source = "overlay/tools/fwprep/launchd.go"
    old = "4e9f9dbd9de69b921d15e163d8c1a10414535d21"
    stamps = []
    for revision in (old, "HEAD"):
        code = subprocess.check_output(["git", "show", revision + ":" + source], cwd=root, text=True)
        parts = [re.search(r"(?m)^const " + k + r" = .*", code)[0]
                 for k in ("launchdPruneVersion", "appModePruneVersion")]
        parts += [re.search(r"(?ms)^func " + k + r"\(.*?^}", code)[0]
                  for k in ("launchdPruneStamp", "appModeStamp")]
        (p / "stamp.go").write_text("""package main
import ("fmt"; "strings"; "encoding/base64")
func isWatch(string)bool{return false}
func hasAppCryptex(r string)bool{return r[0]=='1'}
func ipaBoard(r string)bool{return r[1]>='2'}
func gestaltCached(r string)bool{return r[1]=='3'}
func appMode(r string)bool{return r[1]!='0'}
""" + "\n".join(parts) + """
func main(){for _,r:=range []string{"00","01","02","03","10","11","12","13"}{
fmt.Println(base64.StdEncoding.EncodeToString([]byte(launchdPruneStamp(r)+appModeStamp(r))))}}
""")
        values = subprocess.check_output(["go", "run", "stamp.go"], cwd=p, text=True).splitlines()
        assert len(set(values)) == 8, revision
        stamps.extend(values)
    panel = root / "overlay/app/src/dev/idroid/panel"
    subprocess.run(["javac", "--release", "8", "-d", directory, str(panel / "RootPreflight.java"),
                    str(panel / "LaunchdPlistCheck.java"), str(root / "tools/android/RootPreflightTest.java")], check=True)
    native = {"/System/Library/LaunchDaemons/com.apple.backboardd.plist": {"Program": "/usr/libexec/backboardd"}}
    own = {"/System/Library/LaunchDaemons/dev.idroid.installd.plist": {"Program": "/usr/libexec/idroid-installd"}}
    for name, jobs in (("original", native), ("current", own)):
        (p / name).write_bytes(plistlib.dumps({"LaunchDaemons": jobs}, fmt=plistlib.FMT_BINARY))
    subprocess.run(["java", "-cp", directory, "dev.idroid.panel.RootPreflightTest",
                    "--stamps", str(p / "original"), str(p / "current"), *stamps], check=True)
