// SPDX-License-Identifier: GPL-3.0-or-later

#include "prealloc.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace idroid::prealloc {

namespace {

constexpr int32_t kFromEnd = 3;     // F_PEOFPOSMODE
constexpr int32_t kFromVolume = 4;  // F_VOLPOSMODE: at a place on the disk, which only a hint can be here
constexpr int64_t kBlock = 4096;    // the guest volume's (fill_statfs)

constexpr char kAudioModels[] = "/private/var/mobile/tmp/com.apple.audiomxd/Cache/";

bool audio_model(int fd) {
  char link[32], path[4096];
  snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
  const ssize_t n = readlink(link, path, sizeof path - 1);
  if (n <= 0) return false;
  path[n] = 0;
  return strstr(path, kAudioModels) != nullptr;
}

}  // namespace

int reserve(int fd, Store* store) {
  store->allocated = 0;
  const int flags = fcntl(fd, F_GETFL);
  if (flags < 0) return errno;
  struct stat st;
  if (fstat(fd, &st) != 0) return errno;
  if (!S_ISREG(st.st_mode) || (flags & O_ACCMODE) == O_RDONLY) return EBADF;
  const bool placed = store->posmode == kFromEnd      ? store->offset == 0
                      : store->posmode == kFromVolume ? store->offset > 0
                                                      : false;
  if (!placed || store->length < 0) return EINVAL;
  if (audio_model(fd)) return EINVAL;
  if (store->length == 0) return 0;
  if (store->length > INT64_MAX - kBlock - st.st_size) return EFBIG;
  const int64_t length = (store->length + kBlock - 1) / kBlock * kBlock;
  // From the file's end, not from the end of what it has reserved: iOS gives unused space back at the
  // close, Linux does not, so asking again must not add to it.
  int r;
  do r = fallocate(fd, FALLOC_FL_KEEP_SIZE, st.st_size, length);
  while (r != 0 && errno == EINTR);
  if (r != 0) return errno;
  store->allocated = length;
  return 0;
}

}  // namespace idroid::prealloc
