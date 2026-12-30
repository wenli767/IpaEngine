#!/usr/bin/env python3
"""Compile and test the actual shipped Java system-priority ordering method."""
from pathlib import Path
import re
import subprocess
import tempfile

source = Path("overlay/app/src/dev/idroid/panel/Gpu.java").read_text()
a = source.index("    private static List<Attempt> attempts(Context c, File home, DriverPolicy policy) {")
b = source.index("    /** Without the attempts", a)
call = source[a:b]
if not re.search(r"if\s*\(policy\.driver\s*==\s*DriverMode\.SYSTEM\)\s*prioritizeSystemAttempts\(order\);", call):
    raise AssertionError("System preference must guard adapter-priority change")
if call.index("prioritizeSystemAttempts(order)") < call.index("promoteRemembered(order"):
    raise AssertionError("explicit System must override a remembered bundled candidate")
a = source.index("    static void prioritizeSystemAttempts(List<Attempt> order) {")
depth, end = 0, None
for i in range(source.index("{", a), len(source)):
    depth += (source[i] == "{") - (source[i] == "}")
    if depth == 0:
        end = i + 1
        break
if end is None:
    raise AssertionError("unterminated source method")
method = source[a:end]
java = """
import java.util.*;
public final class GpuDriverPriorityHarness {
    enum Driver { SYSTEM, TURNIP, PANVK }
    static class Attempt {
        final Driver driver;
        final boolean small, adapt;
        Attempt(Driver d, boolean s, boolean a) { driver=d; small=s; adapt=a; }
    }
""" + method + """
    static void check(List<Attempt> actual, Attempt... expected) {
        if (actual.size()!=expected.length) throw new AssertionError("candidate count changed");
        for (int i=0;i<expected.length;i++)
            if (actual.get(i)!=expected[i]) throw new AssertionError("candidate order " + i);
    }
    public static void main(String[] args) {
        Attempt full=new Attempt(Driver.SYSTEM,false,false);
        Attempt small=new Attempt(Driver.SYSTEM,true,false);
        Attempt adapter=new Attempt(Driver.SYSTEM,true,true);
        Attempt turnip=new Attempt(Driver.TURNIP,false,false);
        Attempt panvk=new Attempt(Driver.PANVK,false,false);
        Attempt service=new Attempt(Driver.TURNIP,true,false);
        List<Attempt> order=new ArrayList<>(Arrays.asList(full,turnip,panvk,small,adapter,service));
        prioritizeSystemAttempts(order);
        check(order,full,small,adapter,turnip,panvk,service);
        order=new ArrayList<>(Arrays.asList(adapter,turnip,full,small));
        prioritizeSystemAttempts(order);
        check(order,adapter,full,small,turnip);
        order=new ArrayList<>(Arrays.asList(turnip,panvk,service));
        prioritizeSystemAttempts(order);
        check(order,turnip,panvk,service);
        order=new ArrayList<>(Arrays.asList(full,small,adapter));
        prioritizeSystemAttempts(order);
        check(order,full,small,adapter);
        System.out.println("Actual GPU System ordering method PASSED");
    }
}
"""
with tempfile.TemporaryDirectory(prefix="ipa-gpu-") as folder:
    path=Path(folder)/"GpuDriverPriorityHarness.java"
    path.write_text(java)
    subprocess.run(["javac", str(path)], check=True)
    subprocess.run(["java", "-cp", folder, "GpuDriverPriorityHarness"], check=True)
