#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Extend the *already pinned and overlaid* GPU host with exact frame joins.

Patch context changes after upstream overlay chains: validate full anchor text,
once each. Never fuzz, silently insert a duplicate, or modify renderer behavior.
"""
from pathlib import Path
import sys


def replace_one(text, old, new, path):
    count = text.count(old)
    if count != 1:
        raise SystemExit(f"frame-chain: {path}: expected one anchor, found {count}: {old[:90]!r}")
    return text.replace(old, new)


def install(tree):
    host_path = tree / "gpu/host/gpu-host.cpp"
    display_path = tree / "gpu/host/display_out.hpp"
    host = host_path.read_text()
    display = display_path.read_text()
    edits = [
        (
            "    auto peer = peers_.add(fd);\n",
            """    auto peer = peers_.add(fd);
    // Host display link's source process, resolved by kernel peer credentials.
    uint64_t diagnostic_owner = 0;
    if (ipa_perf_gpu) {
      struct ucred creds{};
      socklen_t length = sizeof creds;
      if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &creds, &length) == 0 &&
          creds.uid == getuid())
        diagnostic_owner = ipa_perf_process(ipa_perf_gpu, creds.pid);
    }
""",
        ),
        (
            "          // The display connection arrives after the startup thread scan.\n",
            """          const uint32_t diagnostic_id = rq.scalars_in == 10 ?
              static_cast<uint32_t>(rq.in[8]) : 0;
          if (diagnostic_owner && diagnostic_id && (diagnostic_id & 3u) == 0)
            ipa_gpu_mark(75, diagnostic_owner, diagnostic_id,
                         uint64_t{1} << 32, ipa_perf_host);
          // The display connection arrives after the startup thread scan.
""",
        ),
        (
            "          rp.out[0] = static_cast<uint64_t>(result);\n"
            "          perf.finish(rp.out[0]);\n",
            """          rp.out[0] = static_cast<uint64_t>(result);
          perf.finish(rp.out[0]);
          if (diagnostic_owner && diagnostic_id && (diagnostic_id & 3u) == 0)
            ipa_gpu_mark(75, diagnostic_owner, diagnostic_id,
                         (uint64_t{2} << 32) | static_cast<uint32_t>(result),
                         ipa_perf_host);
""",
        ),
        (
            "        case gpulink::kPresent: {\n"
            "          if (ipa_gpu_metrics) ipa_presents.fetch_add(1, std::memory_order_relaxed);\n",
            """        case gpulink::kPresent: {
          if (ipa_gpu_metrics) ipa_presents.fetch_add(1, std::memory_order_relaxed);
          const uint32_t diagnostic_id = rq.scalars_in > 3 ?
              static_cast<uint32_t>(rq.in[3]) : 0;
          if (diagnostic_owner && diagnostic_id && (diagnostic_id & 3u) == 0)
            ipa_gpu_mark(75, diagnostic_owner, diagnostic_id,
                         uint64_t{3} << 32, ipa_perf_host);
""",
        ),
        (
            "                              rq.scalars_in > 4 ? rq.in[4] : 0, frame ? &*frame : nullptr);\n"
            "          if (frame) {\n",
            """                              rq.scalars_in > 4 ? rq.in[4] : 0, frame ? &*frame : nullptr);
          if (diagnostic_owner && diagnostic_id && (diagnostic_id & 3u) == 0)
            ipa_gpu_mark(75, diagnostic_owner, diagnostic_id,
                         (uint64_t{4} << 32) | static_cast<uint32_t>(rp.result),
                         ipa_perf_host);
          if (frame) {
""",
        ),
    ]
    for a, b in edits:
        host = replace_one(host, a, b, "gpu-host.cpp")
    display = replace_one(
        display,
        "      ipa_gpu_mark(69, ipa_perf_host, seq, ok ? 1 : 0, sure ? 1 : 0);\n",
        """      ipa_gpu_mark(69, ipa_perf_host, seq, ok ? 1 : 0, sure ? 1 : 0);
      if (swap) ipa_gpu_mark(76, ipa_perf_host, swap, seq, (uint64_t(ok) << 32) | sure);
""",
        "display_out.hpp",
    )
    host_path.write_text(host)
    display_path.write_text(display)
    print("frame-chain: exact staged GPU source metadata installed")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: frame-chain.py STAGED_TREE")
    install(Path(sys.argv[1]))
