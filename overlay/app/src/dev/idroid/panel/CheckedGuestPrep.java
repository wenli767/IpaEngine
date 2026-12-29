// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;
import java.io.File;
import java.io.IOException;
import java.util.List;

/** Required fwprep job: never convert a missing binary, nonzero status or timeout to success. */
final class CheckedGuestPrep {
    private CheckedGuestPrep() {}
    static void run(List<String> command, File log, int timeout, int terminateTimeout) throws IOException {
        Process p = new ProcessBuilder(command).redirectErrorStream(true).redirectOutput(log).start();
        try {
            if (!BootWait.exited(p, timeout)) {
                p.destroyForcibly();
                if (!BootWait.exited(p, terminateTimeout))
                    throw new IOException("fwprep job timed out and did not terminate; guest boot blocked");
                throw new IOException("fwprep job timed out; guest boot blocked");
            }
            if (p.exitValue() != 0)
                throw new IOException("fwprep job failed (exit " + p.exitValue() + "); see fwprep-job.log");
        } catch (InterruptedException e) {
            p.destroyForcibly();
            Thread.currentThread().interrupt();
            throw new IOException("fwprep job interrupted; guest boot blocked", e);
        }
    }
}
