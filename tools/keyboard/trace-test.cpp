// SPDX-License-Identifier: GPL-3.0-or-later
#include "timeline.h"
#include "log.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

namespace idroid {
uint32_t g_log_mask = 0;
std::vector<std::string> lines;
void logf(const char* fmt, ...) {
  char buf[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof buf, fmt, args);
  va_end(args);
  lines.emplace_back(buf);
}
}

int main() {
  using namespace idroid;
  timeline::exec(4, "/Applications/InputUI.app/InputUI");
  timeline::exit(4, 0);
  assert(lines.empty());
  timeline::keyboard_trace = true;
  timeline::exec(5, "/Applications/InputUI.app/InputUI");
  timeline::exit(5, 0);
  assert(lines.size() == 2 && lines.back().find("exit 5 InputUI") != std::string::npos);
  timeline::exec(6, "/private/app/should-never-appear");
  for (int i = 0; i < 100000; i++) timeline::keyboard_probe();
  timeline::exit(6, 0);
  assert(lines.size() == 8);
  for (const auto& line : lines) assert(line.find("should-never-appear") == std::string::npos);
}
