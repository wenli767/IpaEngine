// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef IPA_PERF_H
#define IPA_PERF_H

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
static_assert(__atomic_always_lock_free(8, 0), "performance ring requires lock-free 64-bit atomics");
#else
_Static_assert(__atomic_always_lock_free(8, 0), "performance ring requires lock-free 64-bit atomics");
#endif

enum ipa_perf_partition { IPA_META, IPA_ANDROID, IPA_GUEST, IPA_GPU, IPA_DISPLAY, IPA_INCIDENT, IPA_IDENTITY, IPA_SUMMARY };
static const uint32_t ipa_perf_slots[] = {4096, 65536, 131072, 131072, 65536, 32768, 16384, 65536};
enum { IPA_PERF_HEADER = 8192, IPA_PERF_SIZE = IPA_PERF_HEADER + 512000 * 64 };
#define IPA_PERF_MAGIC UINT64_C(0x4950415045524633)
#define IPA_PERF_BUSY (UINT64_C(1) << 63)

struct ipa_perf_record {
  uint64_t sequence, begin, end, event, source, a, b, c;
};

struct ipa_perf_header {
  uint64_t magic, boot, begin, wall_millis, clock_ticks;
  uint64_t reserved[3];
  uint64_t cursor[8], lost[8];
  uint64_t producer_sequence;
  uint64_t identities[768];
  uint64_t limits[33];
  // Mutated under the IOSurface allocator's shared lock. The Android sampler
  // reads a coherent snapshot without taking that lock.
  uint64_t surface_sequence, surface_capacity, surface_bytes, surface_peak;
  uint64_t surface_retiring, surface_count, surface_inconsistent;
  uint64_t diagnostic_limits[6];
  // Private IPC correlation slots (never exported). Protected by existing IPC lock.
  struct { uint64_t key, token; } diagnostic_ipc[64];
  // Private targeted sampler mailbox. Never exported; opaque ids map to
  // host TID/start ticks through the existing identity table.
  uint64_t writer_seq, writer_generation, writer_owner, writer_image,
      writer_alias, writer_sampler, writer_seen;

};

// Single active speaker generation. A newer generation replaces an older
// one; old writers cannot replace the new target. Never block on audio thread.
static inline int ipa_perf_writer_publish(struct ipa_perf_header* h, uint64_t generation,
    uint64_t owner, uint64_t image, uint64_t alias, uint64_t sampler, uint64_t seen) {
  if (!h || !generation || !owner || !image || !alias || !seen) return 0;
  uint64_t seq = __atomic_load_n(&h->writer_seq, __ATOMIC_ACQUIRE);
  if ((seq & 1) || !__atomic_compare_exchange_n(&h->writer_seq, &seq, seq + 1, 0,
       __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 0;
  uint64_t prior = __atomic_load_n(&h->writer_generation, __ATOMIC_RELAXED);
  int accepted = generation > prior || (generation == prior &&
      __atomic_load_n(&h->writer_owner, __ATOMIC_RELAXED) == owner &&
      __atomic_load_n(&h->writer_image, __ATOMIC_RELAXED) == image);
  if (accepted) {
    __atomic_store_n(&h->writer_generation, generation, __ATOMIC_RELAXED);
    __atomic_store_n(&h->writer_owner, owner, __ATOMIC_RELAXED);
    __atomic_store_n(&h->writer_image, image, __ATOMIC_RELAXED);
    __atomic_store_n(&h->writer_alias, alias, __ATOMIC_RELAXED);
    __atomic_store_n(&h->writer_sampler, sampler, __ATOMIC_RELAXED);
    __atomic_store_n(&h->writer_seen, seen, __ATOMIC_RELAXED);
  }
  __atomic_store_n(&h->writer_seq, seq + 2, __ATOMIC_RELEASE);
  return accepted;
}
static inline void ipa_perf_writer_retire(struct ipa_perf_header* h, uint64_t owner, uint64_t image) {
  if (!h || !owner || !image) return;
  uint64_t seq = __atomic_load_n(&h->writer_seq, __ATOMIC_ACQUIRE);
  if ((seq & 1) || !__atomic_compare_exchange_n(&h->writer_seq, &seq, seq + 1, 0,
       __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
  if (__atomic_load_n(&h->writer_owner, __ATOMIC_RELAXED) == owner &&
      __atomic_load_n(&h->writer_image, __ATOMIC_RELAXED) == image) {
    // Keep generation high-water mark to prevent resurrection by old writers.
    __atomic_store_n(&h->writer_owner, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&h->writer_sampler, 0, __ATOMIC_RELAXED);
  }
  __atomic_store_n(&h->writer_seq, seq + 2, __ATOMIC_RELEASE);
}

// Output: generation, owner, image, alias, sampler identity, last publication,
// private packed process identity, private packed thread identity.
// Validate /proc start identity before consuming private keys.
static inline int ipa_perf_writer_snapshot(struct ipa_perf_header* h, uint64_t out[8]) {
  if (!h) return 0;
  uint64_t seq = __atomic_load_n(&h->writer_seq, __ATOMIC_ACQUIRE);
  if (!seq || (seq & 1)) return 0;
  out[0] = __atomic_load_n(&h->writer_generation, __ATOMIC_RELAXED);
  out[1] = __atomic_load_n(&h->writer_owner, __ATOMIC_RELAXED);
  out[2] = __atomic_load_n(&h->writer_image, __ATOMIC_RELAXED);
  out[3] = __atomic_load_n(&h->writer_alias, __ATOMIC_RELAXED);
  out[4] = __atomic_load_n(&h->writer_sampler, __ATOMIC_RELAXED);
  out[5] = __atomic_load_n(&h->writer_seen, __ATOMIC_RELAXED);
  out[6] = out[1] && out[1] <= 768 ? __atomic_load_n(&h->identities[out[1]-1], __ATOMIC_RELAXED) : 0;
  out[7] = out[4] && out[4] <= 768 ? __atomic_load_n(&h->identities[out[4]-1], __ATOMIC_RELAXED) : 0;
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  return seq == __atomic_load_n(&h->writer_seq, __ATOMIC_RELAXED) && out[0] != 0 && out[1] != 0;
}

static inline uint64_t ipa_perf_clock(clockid_t clock) {
  struct timespec ts;
  return clock_gettime(clock, &ts) == 0
      ? (uint64_t)ts.tv_sec * 1000000000 + (uint64_t)ts.tv_nsec : 0;
}

static inline uint64_t ipa_perf_now(void) { return ipa_perf_clock(CLOCK_MONOTONIC); }

static inline struct ipa_perf_header* ipa_perf_open(const char* path, uint64_t boot) {
  if (!path || !boot) return NULL;
  int fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return NULL;
  struct stat st;
  void* view = MAP_FAILED;
  if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == IPA_PERF_SIZE)
    view = mmap(NULL, IPA_PERF_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if (view == MAP_FAILED) return NULL;
  struct ipa_perf_header* h = (struct ipa_perf_header*)view;
  if (h->magic != IPA_PERF_MAGIC || h->boot != boot) {
    munmap(view, IPA_PERF_SIZE);
    return NULL;
  }
  return h;
}

static inline struct ipa_perf_header* ipa_perf_environment(void) {
  const char* boot = getenv("IPA_PERF_BOOT");
  return boot ? ipa_perf_open(getenv("IPA_PERF_FILE"), strtoull(boot, NULL, 10)) : NULL;
}

static inline uint64_t ipa_perf_producer(struct ipa_perf_header* h) {
  return h ? __atomic_add_fetch(&h->producer_sequence, 1, __ATOMIC_RELAXED) : 0;
}

// The internal table contains host PID and start ticks. It is never copied into an export.
// The assigned slot is a boot-local opaque identity. A full table returns unknown (0).
static inline uint64_t ipa_perf_identity(struct ipa_perf_header* h, uint32_t pid, uint64_t ticks) {
  if (!h || !pid || !ticks) return 0;
  const uint64_t key = ((uint64_t)pid << 32) | (uint32_t)ticks;
  for (unsigned rank = 0; rank < 768; ++rank) {
    uint64_t* slot = &h->identities[rank];
    uint64_t val = __atomic_load_n(slot, __ATOMIC_RELAXED);
    if (!val && __atomic_compare_exchange_n(slot, &val, key, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
      return rank + 1;
    if (val == key) return rank + 1;
  }
  return 0;
}

// Safe startup/connection paths only. Signal hooks use the cached process identity.
static inline uint64_t ipa_perf_process(struct ipa_perf_header* h, int pid) {
  if (!h || pid <= 0) return 0;
  char path[64], line[4096];
  snprintf(path, sizeof path, "/proc/%d/stat", pid);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  ssize_t n = read(fd, line, sizeof line - 1);
  close(fd);
  if (n <= 0) return 0;
  char* end = line + n;
  *end = 0;
  while (end > line && *end != ')') --end;
  if (end == line) return 0;
  for (int field = 3; field <= 22; ++field) {
    while (*++end == ' ') {}
    if (field == 22) return ipa_perf_identity(h, (uint32_t)pid, strtoull(end, NULL, 10));
    while (*end && *end != ' ') ++end;
    if (!*end) break;
  }
  return 0;
}

// The producer never waits for a reader or another writer. Busy slots are dropped.
// Atomic payload words plus the sequence on either side let a reader discard a torn record.
// A writer interrupted by a crash can leave a busy slot. Future wraps drop that slot too.
static inline void ipa_perf_write(struct ipa_perf_header* h, enum ipa_perf_partition p, uint64_t event,
                                  uint64_t begin, uint64_t end, uint64_t source,
                                  uint64_t a, uint64_t b, uint64_t c) {
  if (!h) return;
  // Lifecycle and attribution must survive even when the high-frequency tails wrap.
  switch (event) {
    case 40: case 41: case 49: case 60: case 61: case 62: case 70: case 85: case 108:
      p = IPA_IDENTITY;
      break;
  }
  const uint64_t seq = __atomic_add_fetch(&h->cursor[p], 1, __ATOMIC_RELAXED);
  // Preserve initial mappings if an exceptionally long boot exhausts its journal.
  if (p == IPA_IDENTITY && seq > ipa_perf_slots[p]) {
    __atomic_add_fetch(&h->lost[p], 1, __ATOMIC_RELAXED);
    return;
  }
  size_t offset = IPA_PERF_HEADER;
  for (unsigned i = 0; i < (unsigned)p; ++i) offset += (size_t)ipa_perf_slots[i] * 64;
  struct ipa_perf_record* r = (struct ipa_perf_record*)((char*)h + offset) + (seq - 1) % ipa_perf_slots[p];
  uint64_t old = __atomic_load_n(&r->sequence, __ATOMIC_RELAXED);
  if ((old & IPA_PERF_BUSY) || old >= seq ||
      !__atomic_compare_exchange_n(&r->sequence, &old, seq | IPA_PERF_BUSY, 0,
                                   __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
    __atomic_add_fetch(&h->lost[p], 1, __ATOMIC_RELAXED);
    return;
  }
  __atomic_store_n(&r->begin, begin, __ATOMIC_RELAXED);
  __atomic_store_n(&r->end, end, __ATOMIC_RELAXED);
  __atomic_store_n(&r->event, event, __ATOMIC_RELAXED);
  __atomic_store_n(&r->source, source, __ATOMIC_RELAXED);
  __atomic_store_n(&r->a, a, __ATOMIC_RELAXED);
  __atomic_store_n(&r->b, b, __ATOMIC_RELAXED);
  __atomic_store_n(&r->c, c, __ATOMIC_RELAXED);
  __atomic_store_n(&r->sequence, seq, __ATOMIC_RELEASE);
}

static inline void ipa_perf_surface_delta(struct ipa_perf_header* h, uint64_t capacity,
                                          int64_t bytes, int64_t retiring, int64_t count) {
  if (!h || __atomic_load_n(&h->surface_inconsistent, __ATOMIC_RELAXED)) return;
  const uint64_t limit = capacity ? capacity : __atomic_load_n(&h->surface_capacity, __ATOMIC_RELAXED);
  const uint64_t live = __atomic_load_n(&h->surface_bytes, __ATOMIC_RELAXED) + (uint64_t)bytes;
  const uint64_t pending = __atomic_load_n(&h->surface_retiring, __ATOMIC_RELAXED) + (uint64_t)retiring;
  const uint64_t surfaces = __atomic_load_n(&h->surface_count, __ATOMIC_RELAXED) + (uint64_t)count;
  if (!limit || live > limit || pending > live || surfaces > 4096) {
    __atomic_store_n(&h->surface_inconsistent, 1, __ATOMIC_RELEASE);
    return;
  }
  __atomic_add_fetch(&h->surface_sequence, 1, __ATOMIC_ACQ_REL);
  __atomic_store_n(&h->surface_capacity, limit, __ATOMIC_RELAXED);
  __atomic_store_n(&h->surface_bytes, live, __ATOMIC_RELAXED);
  __atomic_store_n(&h->surface_retiring, pending, __ATOMIC_RELAXED);
  __atomic_store_n(&h->surface_count, surfaces, __ATOMIC_RELAXED);
  if (live > __atomic_load_n(&h->surface_peak, __ATOMIC_RELAXED))
    __atomic_store_n(&h->surface_peak, live, __ATOMIC_RELAXED);
  __atomic_add_fetch(&h->surface_sequence, 1, __ATOMIC_RELEASE);
}

static inline int ipa_perf_surface_snapshot(struct ipa_perf_header* h, uint64_t out[5]) {
  if (!h) return 0;
  const uint64_t seq = __atomic_load_n(&h->surface_sequence, __ATOMIC_ACQUIRE);
  if (seq & 1) return 0;
  out[0] = __atomic_load_n(&h->surface_capacity, __ATOMIC_RELAXED);
  out[1] = __atomic_load_n(&h->surface_bytes, __ATOMIC_RELAXED);
  out[2] = __atomic_load_n(&h->surface_retiring, __ATOMIC_RELAXED);
  out[3] = __atomic_load_n(&h->surface_count, __ATOMIC_RELAXED);
  out[4] = __atomic_load_n(&h->surface_peak, __ATOMIC_RELAXED);
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  if (__atomic_load_n(&h->surface_inconsistent, __ATOMIC_ACQUIRE)) return -1;
  return seq == __atomic_load_n(&h->surface_sequence, __ATOMIC_RELAXED) && out[0] != 0 && out[1] != 0;
}

static inline void ipa_perf_mark(struct ipa_perf_header* h, enum ipa_perf_partition p, uint64_t event,
                                 uint64_t source, uint64_t a, uint64_t b, uint64_t c) {
  if (!h) return;
  uint64_t now = ipa_perf_now();
  ipa_perf_write(h, p, event, now, now, source, a, b, c);
}

// Per-lane quotas bound representative event pairs across all guest threads and
// processes. Fast events cannot consume another timing category's quota.
static inline int ipa_perf_admit(struct ipa_perf_header* h, unsigned lane,
                                  uint64_t now, unsigned per_second) {
  if (!h || lane >= 39) return 0;
  uint64_t* limit = lane < 33 ? &h->limits[lane] : &h->diagnostic_limits[lane - 33];
  const uint64_t sec = (now / 1000000000ull) << 32;
  uint64_t old = __atomic_load_n(limit, __ATOMIC_RELAXED);
  for (int attempt = 0; attempt < 3; ++attempt) {
    if ((old >> 32) > (sec >> 32)) return 0;
    uint64_t next = (old >> 32) == (sec >> 32) ? old + 1 : sec + 1;
    if ((uint32_t)next > per_second) return 0;
    if (__atomic_compare_exchange_n(limit, &old, next, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return 1;
  }
  return 0;
}

// Split existing admission budget (16 messages/s) and slots (64 total).
// An independently selected compiler endpoint cannot be starved by generic IPC.
static inline unsigned ipa_perf_ipc_slot(uint64_t key, int compiler) {
  return compiler ? 48 + (unsigned)((key >> 7) % 16) : (unsigned)((key >> 7) % 48);
}
// Caller holds the existing shared IPC lock. Both admission lanes represent
// the actual enqueued message; a compiler reservation must not hide dequeue.
static inline int ipa_perf_ipc_tracked(struct ipa_perf_header* h, uint64_t key) {
  return h && key && (h->diagnostic_ipc[ipa_perf_ipc_slot(key, 0)].key == key ||
                      h->diagnostic_ipc[ipa_perf_ipc_slot(key, 1)].key == key);
}
static inline int ipa_perf_ipc_admit(struct ipa_perf_header* h, uint64_t now, int compiler) {
  return ipa_perf_admit(h, compiler ? 36 : 35, now, compiler ? 4 : 12);
}

// A bounded summary for a single producer/category. Try-locking means a signal
// interrupting the same producer can only drop a sample, never wait on itself.
// Counts refer to measured updates. Separate raw detail describes exact records.
struct ipa_perf_aggregate {
  uint64_t busy, count, first, max_value;
};

static inline void ipa_perf_aggregate(struct ipa_perf_header* h, struct ipa_perf_aggregate* stats,
                                      uint64_t now, uint64_t source, uint64_t category, uint64_t value) {
  if (!h || !now) return;
  if (__atomic_exchange_n(&stats->busy, 1, __ATOMIC_ACQUIRE)) {
    __atomic_add_fetch(&h->lost[IPA_SUMMARY], 1, __ATOMIC_RELAXED);
    return;
  }
  if (stats->count && now >= stats->first && now - stats->first >= 1000000000ull) {
    ipa_perf_write(h, IPA_SUMMARY, 87, stats->first, now, source, category, stats->count, stats->max_value);
    stats->count = 0;
    stats->max_value = 0;
  }
  if (!stats->count) stats->first = now;
  ++stats->count;
  if (value > stats->max_value) stats->max_value = value;
  __atomic_store_n(&stats->busy, 0, __ATOMIC_RELEASE);
}

#ifdef __cplusplus
}
#endif
#endif
