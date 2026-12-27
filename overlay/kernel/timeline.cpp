// SPDX-License-Identifier: GPL-3.0-or-later

#include "timeline.h"

#include <time.h>

#include <atomic>
#include <cstring>

#include "log.h"

namespace idroid::timeline {
namespace {

uint64_t now_ms() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000 + static_cast<uint64_t>(ts.tv_nsec) / 1000000;
}

// This process's events seen already (process-local; cleared at exec). Open addressing; a
// full table logs everything again, which is only more lines.
constexpr uint32_t kSlots = 1024;
uint64_t g_seen[kSlots];

bool first_time(uint64_t key) {
  key |= 1;  // 0 is an empty slot
  uint32_t i = static_cast<uint32_t>(key ^ (key >> 29)) & (kSlots - 1);
  for (uint32_t n = 0; n < kSlots; ++n, i = (i + 1) & (kSlots - 1)) {
    if (g_seen[i] == key) return false;
    if (!g_seen[i]) {
      g_seen[i] = key;
      return true;
    }
  }
  return true;
}

uint64_t hash(const char* s, size_t n) {
  uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<uint8_t>(s[i])) * 1099511628211ull;
  return h;
}

uint32_t u32(const uint8_t* p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}

// In an XPC message ("CPX@", version, then a dictionary of 4-aligned entries: key, type,
// value), the string value of key "name" and the integer value of "routine".
bool xpc_name(const uint8_t* b, uint32_t len, const char** name, uint32_t* name_len, int64_t* routine) {
  uint32_t at = 0;
  for (; at + 4 <= len; ++at)
    if (memcmp(b + at, "CPX@", 4) == 0) break;
  if (at + 4 > len) return false;
  bool found = false;
  *routine = -1;
  for (uint32_t i = at; i + 16 <= len; i += 4) {
    if (memcmp(b + i, "name\0\0\0\0", 8) == 0 && u32(b + i + 8) == 0x9000) {
      uint32_t n = u32(b + i + 12);
      if (n < 2 || n > 256 || i + 16 + n > len) continue;
      *name = reinterpret_cast<const char*>(b + i + 16);
      *name_len = n - 1;
      found = true;
    } else if (memcmp(b + i, "routine\0", 8) == 0 && u32(b + i + 8) == 0x4000 && i + 20 <= len) {
      memcpy(routine, b + i + 12, 8);
    }
  }
  return found;
}

std::atomic<uint64_t> g_swap_last{0};
std::atomic<uint32_t> g_swaps{0};

}  // namespace

bool on() { return log_on(Log::kTime); }

bool keyboard_trace = false;
static const char* keyboard_role;
static int32_t keyboard_pid;
static std::atomic<unsigned> probes{0};

// One of the twelve repeated resource variants. At most six records per image.
void keyboard_probe() {
  unsigned n = probes.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n == 1 || n == 16 || n == 256 || n == 1024 || n == 4096 || n == 16384)
    logf("K %llu pid=%d mic-symbol-probes=%u", static_cast<unsigned long long>(now_ms()), keyboard_pid, n);
}

void start(int32_t pid) {
  if (on()) logf("T %llu start %d", static_cast<unsigned long long>(now_ms()), pid);
}

void exec(int32_t pid, const char* path) {
  memset(g_seen, 0, sizeof g_seen);
  if (keyboard_trace) {
    const char* base = strrchr(path, '/');
    base = base ? base + 1 : path;
    keyboard_role = nullptr;
    keyboard_pid = pid;
    probes.store(0, std::memory_order_relaxed);
    const char* const names[] = {"InputUI", "assistantd", "corespeechd", "ipa-board"};
    for (const char* name : names)
      if (!strcmp(name, base)) keyboard_role = name;
    if (keyboard_role)
      logf("K %llu exec %d %s", static_cast<unsigned long long>(now_ms()), pid, keyboard_role);
  }
  if (on()) logf("T %llu exec %d %s", static_cast<unsigned long long>(now_ms()), pid, path);
}

void exit(int32_t pid, int status) {
  if (keyboard_trace && keyboard_role && pid == keyboard_pid)
    logf("K %llu exit %d %s status=%d", static_cast<unsigned long long>(now_ms()), pid, keyboard_role, status);
  if (on()) logf("T %llu exit %d %#x", static_cast<unsigned long long>(now_ms()), pid, status);
}

void send(int32_t from, int32_t to, bool service, bool rpc, const uint8_t* body, uint32_t len) {
  if (!on() || to < 0 || to == from) return;
  if (to == 1) {
    const char* name;
    uint32_t n;
    int64_t routine;
    if (body && xpc_name(body, len, &name, &n, &routine) && first_time(hash(name, n) << 1))
      logf("T %llu look %d %lld %.*s", static_cast<unsigned long long>(now_ms()), from,
           static_cast<long long>(routine), static_cast<int>(n), name);
    return;
  }
  const char* kind = service ? "svc" : rpc ? "rpc" : "one";
  const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(to)) << 34) | (service ? 8u : rpc ? 4u : 2u);
  if (first_time(key))
    logf("T %llu send %d %d %s", static_cast<unsigned long long>(now_ms()), from, to, kind);
}

void swap() {
  if (!on()) return;
  const uint32_t n = g_swaps.fetch_add(1) + 1;
  const uint64_t t = now_ms();
  uint64_t last = g_swap_last.load();
  if (last && t - last < 1000) return;
  if (!g_swap_last.compare_exchange_strong(last, t)) return;
  g_swaps.fetch_sub(n);
  logf("T %llu swap %u", static_cast<unsigned long long>(t), n);
}

}  // namespace idroid::timeline
