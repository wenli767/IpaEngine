// SPDX-License-Identifier: GPL-3.0-or-later

#include "crypto_check.h"

#include <fcntl.h>
#include <sys/auxv.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "log.h"
#include "path.h"
#include "vm.h"

namespace idroid::crypto_check {
namespace {

constexpr const char* kProgram = "/usr/libexec/cc_fips_test";
constexpr const char* kDir = "/private/var/idroid";
constexpr const char* kPassed = "/private/var/idroid/crypto-check";  // what it passed with
constexpr const char* kPart = "/private/var/idroid/crypto-check.part";

bool g_whole;  // this process runs the whole test

// What the result depends on: ikernel (Android gives each installation of the app another path), the
// shared cache, which has corecrypto, and the processor. False where that is not known.
bool key(char* out, size_t size) {
  char exe[512];
  const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  struct stat st;
  if (n <= 0 || stat("/proc/self/exe", &st) != 0) return false;
  exe[n] = 0;
  const auto* cache = reinterpret_cast<const uint8_t*>(vm::kSharedRegionBase);
  if (vm::is_free(vm::kSharedRegionBase, vm::kPage) || memcmp(cache, "dyld_v1", 7) != 0) return false;
  char uuid[33];
  for (int i = 0; i < 16; ++i) snprintf(uuid + 2 * i, 3, "%02x", cache[0x58 + i]);
  const int len = snprintf(out, size, "ikernel %s %lld %lld\ncache %s\nhwcap %lx %lx\n", exe,
                           static_cast<long long>(st.st_size), static_cast<long long>(st.st_mtime), uuid,
                           getauxval(AT_HWCAP), getauxval(AT_HWCAP2));
  return len > 0 && static_cast<size_t>(len) < size;
}

bool passed(const char* want) {
  char host[path::kMax], have[1024];
  if (path::resolve(kPassed, true, host) != 0) return false;
  const int fd = open(host, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const ssize_t n = read(fd, have, sizeof have);
  close(fd);
  return n == static_cast<ssize_t>(strlen(want)) && memcmp(have, want, n) == 0;
}

}  // namespace

void exec(const char* path, int& argc, char**& argv) {
  g_whole = false;
  // With arguments it is someone's own run.
  if (strcmp(path, kProgram) != 0 || argc != 1) return;
  char now[1024];
  if (!key(now, sizeof now)) return;
  if (!passed(now)) {
    g_whole = true;
    return;
  }
  char** next = static_cast<char**>(calloc(3, sizeof(char*)));
  if (!next) return;
  next[0] = argv[0];
  next[1] = strdup("--disable");
  free(argv);
  argv = next;
  argc = 2;
  ILOG(kLoad, "crypto check: passed before, skipped");
}

void exit(int status) {
  if (!g_whole || status != 0) return;
  g_whole = false;
  char now[1024], dir[path::kMax], part[path::kMax], file[path::kMax];
  if (!key(now, sizeof now) || path::resolve(kDir, true, dir) != 0) return;
  mkdir(dir, 0755);
  if (path::resolve(kPart, false, part) != 0 || path::resolve(kPassed, false, file) != 0) return;
  const int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return;
  const ssize_t len = static_cast<ssize_t>(strlen(now)), n = write(fd, now, len);
  if (close(fd) != 0 || n != len || rename(part, file) != 0) unlink(part);
  else ILOG(kLoad, "crypto check: passed");
}

}  // namespace idroid::crypto_check
