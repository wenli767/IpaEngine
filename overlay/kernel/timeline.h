// SPDX-License-Identifier: GPL-3.0-or-later

// The start's timeline (--log time): one line per event, "T MS EVENT ...", MS from
// CLOCK_MONOTONIC (the same clock in every process):
//   T MS start PID                     ikernel's main
//   T MS exec PID PATH                 a process takes on a program
//   T MS exit PID STATUS
//   T MS look PID ROUTINE NAME         an XPC message to launchd naming a service (a lookup,
//                                      a check-in, ...); once per process and name
//   T MS send PID TO svc|rpc|one       the first message from PID to a port process TO holds:
//                                      svc, a service port TO checked in with launchd; else
//                                      rpc (it has a reply port) or one. Replies are left out
//   T MS swap N                        the display showed N pictures since the last line (the
//                                      first at once, then at most one line a second)
// tools/measure/timeline.py turns it into a timeline and an app's service closure.
#pragma once
#include <cstdint>

namespace idroid::timeline {

bool on();
// Separate from --log time: never collect generic service names or paths.
extern bool keyboard_trace;
void keyboard_probe();
void start(int32_t pid);
// A new program in this process: its own lookups and messages are counted again.
void exec(int32_t pid, const char* path);
void exit(int32_t pid, int status);
// A guest message from `from` to a port whose receive right process `to` holds; `service`:
// one launchd gave it.
void send(int32_t from, int32_t to, bool service, bool rpc, const uint8_t* body, uint32_t len);
void swap();

}  // namespace idroid::timeline
