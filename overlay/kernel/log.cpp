// SPDX-License-Identifier: GPL-3.0-or-later

#include "log.h"

#include <linux/falloc.h>
#include <sys/stat.h>

#include <atomic>
#include <cerrno>
#include <cstring>

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

namespace idroid {

// Silent by default (pass --log missing,trap,... to enable): unbuffered kMissing writes
// otherwise emit hundreds of thousands of lines per boot. Fatal/crash/dump logf() lines
// are unconditional.
uint32_t g_log_mask = 0;
char g_log_only[256];
namespace {
uint32_t g_full = 0;
}
uint32_t g_log_full_mask() { return g_full; }

void log_program(const char* base) {
  if (!g_log_only[0]) return;
  if (!g_full) g_full = g_log_mask;
  constexpr uint32_t kDetail = static_cast<uint32_t>(Log::kTrap) | static_cast<uint32_t>(Log::kEnter) |
                               static_cast<uint32_t>(Log::kVm) | static_cast<uint32_t>(Log::kPath) |
                               static_cast<uint32_t>(Log::kCaller);
  bool match = false;
  size_t n = strlen(base);
  for (const char* p = g_log_only; *p;) {
    const char* e = strchr(p, ',');
    size_t len = e ? static_cast<size_t>(e - p) : strlen(p);
    if (len == n && strncmp(p, base, n) == 0) match = true;
    p += len + (e ? 1 : 0);
  }
  g_log_mask = match ? g_full : (g_full & ~kDetail);
}

void log_init() {
  // Its own open file description in append mode when stderr is a file: guests share
  // stdout/stderr's offset and may seek it (or write over the kernel's lines).
  char link[64], path[512];
  snprintf(link, sizeof link, "/proc/self/fd/2");
  ssize_t n = readlink(link, path, sizeof path - 1);
  struct stat st;
  if (n > 0 && fstat(2, &st) == 0 && S_ISREG(st.st_mode)) {
    path[n] = 0;
    int fd = open(path, O_WRONLY | O_APPEND | O_CLOEXEC);
    if (fd >= 0) {
      dup3(fd, kLogFd, O_CLOEXEC);
      close(fd);
      return;
    }
  }
  dup3(2, kLogFd, O_CLOEXEC);
}

bool is_log_file(int fd, const char* path) {
  struct stat a, b;
  if (fstat(kLogFd, &a) != 0 || !S_ISREG(a.st_mode)) return false;
  int r = path ? stat(path, &b) : fstat(fd, &b);
  return r == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

namespace {
// The log keeps its first kHead bytes and at least its last kTail (LogShare.java shares those).
// What is between becomes a hole in the file, so that it takes no storage.
constexpr off_t kHead = 16 << 20, kTail = 32 << 20, kStep = 4 << 20;
std::atomic<uint32_t> g_written{0};    // by this process since it last looked at the size
std::atomic<off_t> g_hole_end{kHead};  // up to where this process has seen the hole

void trim_log(uint32_t bytes) {
  constexpr uint32_t kLook = 1 << 20;
  if (g_written.fetch_add(bytes, std::memory_order_relaxed) + bytes < kLook) return;
  g_written.store(0, std::memory_order_relaxed);
  const int before = errno;  // the caller may not have read it yet
  struct stat st;
  if (fstat(kLogFd, &st) == 0 && S_ISREG(st.st_mode)) {
    const off_t end = (st.st_size - kTail) & ~off_t{0xffff};
    const off_t from = g_hole_end.load(std::memory_order_relaxed);
    if (end >= from + kStep &&
        fallocate(kLogFd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, from, end - from) == 0)
      g_hole_end.store(end, std::memory_order_relaxed);
  }
  errno = before;
}
}  // namespace

void vlogf(const char* fmt, va_list ap) {
  char buf[4608];
  int n = vsnprintf(buf, sizeof buf - 1, fmt, ap);
  if (n < 0) return;
  if (n > static_cast<int>(sizeof buf) - 2) n = sizeof buf - 2;
  if (n == 0 || buf[n - 1] != '\n') buf[n++] = '\n';
  ssize_t ignored = write(kLogFd, buf, n);
  (void)ignored;
  trim_log(static_cast<uint32_t>(n));
}

void logf(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vlogf(fmt, ap);
  va_end(ap);
}

void fatal(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  logf("ikernel: fatal:");
  vlogf(fmt, ap);
  va_end(ap);
  _exit(134);
}

}  // namespace idroid
