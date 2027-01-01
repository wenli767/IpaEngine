// SPDX-License-Identifier: GPL-3.0-or-later

#include "ipa_perf_guest.h"
#include "lazy.h"

#include <fcntl.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>

#include "loader.h"
#include "log.h"
#include "memobj.h"
#include "names.h"
#include "path.h"
#include "vm.h"

namespace idroid::lazy {
namespace {

constexpr uint64_t kPiece = 64 << 10;       // what a fault in a mapping asks the store for
constexpr uint64_t kCachePiece = 16 << 10;  // the same in the dyld cache: a page, as profiles record
constexpr uint64_t kFilePiece = 256 << 10;  // what a read asks for
constexpr uint64_t kWhole = 1 << 20;        // files up to this size are fetched whole at open
constexpr int kMaxMaps = 4096;
constexpr uint32_t kPool = 4u << 20;        // page states, for 64 GiB of mappings
constexpr int kMaxFiles = 1024;

// A mapping kept track of: its pages' states are g_pool[page0 ...].
struct Map {
  uint64_t addr, size, off;
  uint32_t page0;
  int16_t file;
  bool cache, shared;
  bool tsd;  // code the loader rewrites (rewrite_tpidrro): each fetched piece is rewritten too
  uint8_t prot;  // as mapped
};

bool g_on;
char g_sock[108];
// Record mode (store.record beside the root): every page of the root's files and the cache is
// covered, holes or not, and the first use of each 16 KB page is logged to store-use.log
// ("MS\tNAME\tOFFSET\tLENGTH\tLENGTH\t0", the fetch log's columns: slim profile reads it).
// store-use.table, shared by all processes, has each page logged once.
bool g_record;
constexpr uint64_t kUsePage = 16 << 10;
constexpr uint64_t kSeen = 1ull << 22;  // slots of store-use.table (32 MB, mostly never touched)
uint64_t* g_seen;
char g_use_log[path::kMax];
// The cache's pages with data are covered once the first program is about to run
// (record_cache): a fault before that, on a thread without its signal stack, is not handled.
bool g_cache_covered;
// Per page: 0, or 0x80 | the protection a hole gets once it is fetched. Record mode covers
// pages with data too: 0xC0 | the protection, given back without mapping again (the page
// keeps what ikernel wrote into it, as the cache's patches).
constexpr uint8_t kKept = 0x40;
uint8_t g_pool[kPool];
// Record mode: per page, 0x80 | the protection the guest last gave it.
uint8_t g_want[kPool];
uint32_t g_pool_used;
Map g_maps[kMaxMaps];  // by address, not overlapping
int g_nmaps;
char g_files[kMaxFiles][path::kMax];  // only added to (until reset): read without a lock
int g_nfiles;

int tid() { return static_cast<int>(syscall(SYS_gettid)); }

// One fetch at a time in a process: a second thread at the same piece waits, then finds it.
std::atomic_flag g_busy = ATOMIC_FLAG_INIT;
std::atomic<int> g_owner{0};

struct Hold {
  Hold() {
    while (g_busy.test_and_set(std::memory_order_acquire)) sched_yield();
    g_owner.store(tid(), std::memory_order_relaxed);
  }
  ~Hold() {
    g_owner.store(0, std::memory_order_relaxed);
    g_busy.clear(std::memory_order_release);
  }
};

// A fault while this thread fetches (a signal handler's): waiting would never end.
bool held_here() { return g_owner.load(std::memory_order_relaxed) == tid(); }

// The table of mappings changes under g_table (a writer at a time) with g_seq odd; the fault
// handler reads it without a lock and reads again when g_seq changed.
std::atomic_flag g_table = ATOMIC_FLAG_INIT;
std::atomic<int> g_table_owner{0};
std::atomic<uint32_t> g_seq{0};

struct TableWrite {
  TableWrite() {
    while (g_table.test_and_set(std::memory_order_acquire)) sched_yield();
    g_table_owner.store(tid(), std::memory_order_relaxed);
    g_seq.fetch_add(1, std::memory_order_acq_rel);
  }
  ~TableWrite() {
    g_seq.fetch_add(1, std::memory_order_acq_rel);
    g_table_owner.store(0, std::memory_order_relaxed);
    g_table.clear(std::memory_order_release);
  }
};

bool table_held_here() { return g_table_owner.load(std::memory_order_relaxed) == tid(); }

// The first mapping ending after addr (g_nmaps if none).
int lower(uint64_t addr) {
  int lo = 0, hi = g_nmaps;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (g_maps[mid].addr + g_maps[mid].size <= addr) lo = mid + 1;
    else hi = mid;
  }
  return lo;
}

int find(uint64_t addr) {
  int i = lower(addr);
  return i < g_nmaps && g_maps[i].addr <= addr ? i : -1;
}

// A copy of the mapping at addr, read without the lock.
bool lookup(uint64_t addr, Map* out) {
  for (;;) {
    uint32_t s = g_seq.load(std::memory_order_acquire);
    if (s & 1) {
      sched_yield();
      continue;
    }
    int i = find(addr);
    if (i >= 0) *out = g_maps[i];
    std::atomic_thread_fence(std::memory_order_acquire);
    if (g_seq.load(std::memory_order_relaxed) == s) return i >= 0;
  }
}

uint8_t* state(const Map& m, uint64_t a) { return &g_pool[m.page0 + (a - m.addr) / vm::kPage]; }
uint8_t* want(const Map& m, uint64_t a) { return &g_want[m.page0 + (a - m.addr) / vm::kPage]; }

// The end of the mapping's file bytes, to a host page: a guest page past it can be another
// mapping's (a segment's zero fill), left alone.
uint64_t file_end(const Map& m) { return m.addr + ((m.size + 4095) & ~4095ull); }

// Gives [a, a + len) protection prot back without mapping it again. Code ikernel patched (an
// anonymous copy, vm::write_code) is not made executable again in place: a new copy goes there.
bool give_back(uint64_t a, uint64_t len, int prot) {
  void* at = reinterpret_cast<void*>(a);
  if (mprotect(at, len, prot) == 0) return true;
  void* copy = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (copy == MAP_FAILED || mprotect(at, len, PROT_READ) != 0) {
    logf("ikernel: lazy: protect %#llx: %s", (unsigned long long)a, strerror(errno));
    if (copy != MAP_FAILED) munmap(copy, len);
    return false;
  }
  memcpy(copy, at, len);
  if (mprotect(copy, len, prot) != 0 || mremap(copy, len, len, MREMAP_MAYMOVE | MREMAP_FIXED, at) == MAP_FAILED) {
    logf("ikernel: lazy: copy %#llx: %s", (unsigned long long)a, strerror(errno));
    munmap(copy, len);
    return false;
  }
  return true;
}

// Whether the page can be read now. (/dev/null opened each time: guest fds share the host's
// numbers.)
bool readable(uint64_t page) {
  int fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const bool ok = write(fd, reinterpret_cast<void*>(page), 1) == 1;
  close(fd);
  return ok;
}

// Record mode: a cache page no longer tracked yet still PROT_NONE, while the guest gave it
// access, gets that access back. Only system calls: it runs in the fault handler.
bool unblock(const Map& m, uint64_t page) {
  const uint8_t w = *want(m, page);
  if (!m.cache || !(w & 0x80) || !(w & 7)) return false;
  if (readable(page)) return false;  // the fault is the guest's own
  const uint64_t fe = file_end(m), to = page + vm::kPage < fe ? page + vm::kPage : fe;
  if (page >= to || !give_back(page, to - page, w & 7)) return false;
  static int told;
  if (told++ < 20) logf("ikernel: lazy: %#llx was left PROT_NONE; given back %d", (unsigned long long)page, w & 7);
  memobj::bump_maps_gen();
  return true;
}


char* put(char* p, const char* s) {
  while (*s) *p++ = *s++;
  return p;
}

char* put_dec(char* p, uint64_t v) {
  char t[24];
  int n = 0;
  do t[n++] = static_cast<char>('0' + v % 10); while (v /= 10);
  while (n) *p++ = t[--n];
  return p;
}

uint64_t now_ms() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000 + static_cast<uint64_t>(ts.tv_nsec) / 1000000;
}

// The beside-the-root path NAME ("store.record" ...) in out.
bool beside(const char* name, char* out, size_t cap) {
  const char* root = path::root();
  const char* slash = strrchr(root, '/');
  if (!slash) return false;
  size_t dir = static_cast<size_t>(slash - root), n = strlen(name);
  if (dir + 1 + n + 1 > cap) return false;
  memcpy(out, root, dir);
  out[dir] = '/';
  memcpy(out + dir + 1, name, n + 1);
  return true;
}

// True the first time any process asks for this key.
bool first_use(uint64_t key) {
  if (!g_seen) {
    char t[path::kMax];
    if (!beside("store-use.table", t, sizeof t)) return false;
    int fd = open(t, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    if (ftruncate(fd, static_cast<off_t>(kSeen * 8)) != 0) {
      close(fd);
      return false;
    }
    void* m = mmap(nullptr, kSeen * 8, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return false;
    g_seen = static_cast<uint64_t*>(m);
  }
  key |= 1;
  for (uint64_t i = key & (kSeen - 1), n = 0; n < kSeen; ++n, i = (i + 1) & (kSeen - 1)) {
    uint64_t cur = __atomic_load_n(&g_seen[i], __ATOMIC_ACQUIRE);
    if (cur == key) return false;
    if (cur) continue;
    uint64_t expected = 0;
    if (__atomic_compare_exchange_n(&g_seen[i], &expected, key, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
      return true;
    if (expected == key) return false;
  }
  return false;
}

// Record mode: [off, off + len) of host_path (size bytes) used. Only system calls: it runs in
// the fault handler.
void note_use(const char* host_path, uint64_t off, uint64_t len, uint64_t size) {
  if (!g_record || !len) return;
  const char* name = strstr(host_path, "/files/root/");
  if (!name) return;
  name += 7;  // "root/..."
  uint64_t h = 1469598103934665603ull;
  for (const char* c = name; *c; ++c) h = (h ^ static_cast<uint8_t>(*c)) * 1099511628211ull;
  // Opened for each write: guest fds share the host's numbers, a kept one could be closed.
  int fd = -1;
  for (uint64_t pg = off / kUsePage, last = (off + len - 1) / kUsePage; pg <= last; ++pg) {
    if (!first_use(h ^ (pg * 0x9E3779B97F4A7C15ull))) continue;
    uint64_t at = pg * kUsePage, n = size > at ? size - at : 0;
    if (n > kUsePage) n = kUsePage;
    if (!n) break;
    char line[path::kMax + 96];
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);  // the fetch log's clock
    char* q = put_dec(line, static_cast<uint64_t>(ts.tv_sec) * 1000 + static_cast<uint64_t>(ts.tv_nsec) / 1000000);
    *q++ = '\t';
    q = put(q, name);
    *q++ = '\t';
    q = put_dec(q, at);
    *q++ = '\t';
    q = put_dec(q, n);
    *q++ = '\t';
    q = put_dec(q, n);
    q = put(q, "\t0\n");
    if (fd < 0 && (fd = open(g_use_log, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600)) < 0) return;
    ssize_t w = write(fd, line, static_cast<size_t>(q - line));
    (void)w;
  }
  if (fd >= 0) close(fd);
}

// Asks the store for [off, off + len) of the file, and waits for it. Only system calls: it
// runs in the fault handler. Called with g_busy held (the request's buffer is shared).
bool need(const char* host_path, uint64_t off, uint64_t len) {
  static char req[path::kMax + 64];
  char* p = put(req, "need ");
  p = put_dec(p, off);
  *p++ = ' ';
  p = put_dec(p, len);
  *p++ = ' ';
  p = put(p, host_path);
  *p++ = '\n';
  char reply[64];
  performance::Wait metric(45, 1);
  const long got = names::ask(g_sock, req, static_cast<size_t>(p - req), reply, sizeof reply);
  metric.finish();
  if (got < 0) {
    logf("ikernel: no store at %s for %s: %s", g_sock, host_path, strerror(errno));
    return false;
  }
  if (got >= 3 && memcmp(reply, "ok\n", 3) == 0) return true;
  logf("ikernel: the store did not fetch %s @%llu+%llu: %s", host_path, (unsigned long long)off,
       (unsigned long long)len, got ? reply : "no answer");
  return false;
}

// The root's file p, other than the cache's and the Data volume's: the files fetched lazily.
bool lazy_file(const char* p) {
  const char* rel = names::in_root(p);
  return rel && strncmp(rel, "/private/var/", 13) != 0 && !strstr(rel, "/com.apple.dyld/dyld_shared_cache");
}

bool fd_path(int fd, char* out) {
  char link[32];
  snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
  ssize_t n = readlink(link, out, path::kMax - 1);
  if (n <= 0) return false;
  out[n] = 0;
  return true;
}

// Whether the file has a hole in [lo, hi), on a descriptor of its own (not to move another's
// position).
bool has_hole(const char* p, uint64_t lo, uint64_t hi) {
  int fd = open(p, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  off_t h = lseek(fd, static_cast<off_t>(lo), SEEK_HOLE);
  close(fd);
  return h >= 0 && static_cast<uint64_t>(h) < hi;
}

// Makes the holes of mapping m PROT_NONE, each page remembering prot. Under TableWrite.
void cover(const Map& m, int prot, int fd) {
  const uint64_t end = m.off + m.size, map_hi = file_end(m);
  if (g_record)
    for (uint64_t a = m.addr; a < m.addr + vm::round_up(m.size); a += vm::kPage) *want(m, a) = static_cast<uint8_t>(0x80 | prot);
  if (g_record && (!m.cache || g_cache_covered)) {
    for (uint64_t a = m.addr; a < m.addr + vm::round_up(m.size); a += vm::kPage)
      *state(m, a) = static_cast<uint8_t>(0x80 | kKept | prot);
    mprotect(reinterpret_cast<void*>(m.addr), map_hi - m.addr, PROT_NONE);
  }
  uint64_t holes = 0;
  for (uint64_t pos = m.off; pos < end;) {
    off_t h = lseek(fd, static_cast<off_t>(pos), SEEK_HOLE);
    if (h < 0 || static_cast<uint64_t>(h) >= end) break;
    off_t d = lseek(fd, h, SEEK_DATA);
    uint64_t data = d < 0 || static_cast<uint64_t>(d) > end ? end : static_cast<uint64_t>(d);
    uint64_t lo = vm::round_down(m.addr + (static_cast<uint64_t>(h) - m.off));
    uint64_t hi = vm::round_up(m.addr + (data - m.off));
    for (uint64_t a = lo; a < hi; a += vm::kPage) *state(m, a) = static_cast<uint8_t>(0x80 | prot);
    if (hi > map_hi) hi = map_hi;
    if (lo < hi) {
      mprotect(reinterpret_cast<void*>(lo), hi - lo, PROT_NONE);
      holes += hi - lo;
    }
    pos = data > pos ? data : end;
  }
  if (holes && m.cache)
    ILOG(kLoad, "lazy: %#llx+%#llx: %llu KB to fetch", (unsigned long long)m.addr, (unsigned long long)m.size,
         (unsigned long long)(holes >> 10));
}

void remove_at(int i) {
  memmove(&g_maps[i], &g_maps[i + 1], sizeof(Map) * static_cast<size_t>(g_nmaps - i - 1));
  --g_nmaps;
}

bool insert_at(int i, const Map& m) {
  if (g_nmaps == kMaxMaps) return false;
  memmove(&g_maps[i + 1], &g_maps[i], sizeof(Map) * static_cast<size_t>(g_nmaps - i));
  g_maps[i] = m;
  ++g_nmaps;
  return true;
}

// Takes [lo, hi) out of every mapping (a new mapping there, or none). Under TableWrite.
void carve(uint64_t lo, uint64_t hi) {
  for (int i = lower(lo); i < g_nmaps && g_maps[i].addr < hi;) {
    Map& m = g_maps[i];
    const uint64_t end = m.addr + m.size;
    for (uint64_t a = vm::round_down(lo > m.addr ? lo : m.addr), e = hi < end ? hi : end; a < e; a += vm::kPage)
      *state(m, a) = 0;
    if (m.addr >= lo && end <= hi) {
      remove_at(i);
      continue;
    }
    if (m.addr < lo && end > hi) {
      Map right = m;
      const uint64_t d = hi - m.addr;
      right.addr = hi, right.size = end - hi, right.off += d, right.page0 += static_cast<uint32_t>(d / vm::kPage);
      m.size = lo - m.addr;
      if (!insert_at(i + 1, right))
        logf("ikernel: lazy: too many mappings: %#llx+%#llx is no longer fetched", (unsigned long long)hi,
             (unsigned long long)(end - hi));
      return;
    }
    if (m.addr < lo) {
      m.size = lo - m.addr;
    } else {
      const uint64_t d = hi - m.addr;
      m.addr = hi, m.size = end - hi, m.off += d, m.page0 += static_cast<uint32_t>(d / vm::kPage);
    }
    ++i;
  }
}

int file_index(const char* host_path) {
  for (int f = 0; f < g_nfiles; ++f)
    if (!strcmp(g_files[f], host_path)) return f;
  if (g_nfiles == kMaxFiles) return -1;
  snprintf(g_files[g_nfiles], sizeof g_files[0], "%s", host_path);
  return g_nfiles++;
}

// Keeps track of a mapping of fd, host_path's file, made at addr. Under TableWrite. False when
// the tables are full.
bool add(uint64_t addr, uint64_t size, uint64_t off, int prot, bool shared, bool cache, int fd,
         const char* host_path, bool tsd = false) {
  carve(addr, addr + vm::round_up(size));
  const int file = file_index(host_path);
  const uint32_t pages = static_cast<uint32_t>(vm::round_up(size) / vm::kPage);
  if (file < 0 || g_nmaps == kMaxMaps || kPool - g_pool_used < pages) return false;
  Map m{addr, size, off, g_pool_used, static_cast<int16_t>(file), cache, shared, tsd, static_cast<uint8_t>(prot)};
  memset(&g_pool[g_pool_used], 0, pages);
  memset(&g_want[g_pool_used], 0, pages);
  g_pool_used += pages;
  insert_at(lower(addr), m);
  cover(m, prot, fd);
  return true;
}

// Asks the store for the holes of the root's file p in [off, off + len), in whole pieces.
void fetch_range(const char* p, uint64_t off, uint64_t len, uint64_t size) {
  uint64_t lo = off & ~(kFilePiece - 1), hi = (off + len + kFilePiece - 1) & ~(kFilePiece - 1);
  if (hi > size) hi = size;
  if (lo >= hi || !has_hole(p, lo, hi) || held_here()) return;
  Hold hold;
  uint64_t t0 = now_ms();
  if (need(p, lo, hi - lo))
    ILOG(kLoad, "lazy: fetched %s @%llu+%llu in %llu ms", p, (unsigned long long)lo, (unsigned long long)(hi - lo),
         (unsigned long long)(now_ms() - t0));
}

// The root's lazily fetched file open at fd, with holes: its path and size.
bool lazy_fd(int fd, char* p, uint64_t* size) {
  struct stat st;
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 ||
      (!g_record && static_cast<uint64_t>(st.st_blocks) * 512 >= static_cast<uint64_t>(st.st_size)))
    return false;
  *size = static_cast<uint64_t>(st.st_size);
  return fd_path(fd, p) && lazy_file(p);
}

}  // namespace

void start() {
  g_on = false;
  const char* root = path::root();
  const char* slash = strrchr(root, '/');
  if (!slash) return;
  size_t dir = static_cast<size_t>(slash - root);
  static const char kName[] = "/store.sock";
  if (dir + sizeof kName > sizeof g_sock) return;
  memcpy(g_sock, root, dir);
  memcpy(g_sock + dir, kName, sizeof kName);
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (s < 0) return;
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  memcpy(a.sun_path, g_sock, sizeof g_sock);
  g_on = connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
  close(s);
  char rec[path::kMax];
  g_record = g_on && beside("store.record", rec, sizeof rec) && access(rec, F_OK) == 0 &&
             beside("store-use.log", g_use_log, sizeof g_use_log);
  if (g_on) names::start(g_sock);
  if (g_on) logf("ikernel: lazy store at %s%s", g_sock, g_record ? " (recording uses)" : "");
}

bool enabled() { return g_on; }

void exec(const char* path) {
  if (!g_on || !strstr(path, "/com.apple.WebKit.")) return;
  static const char kReq[] = "ahead web\n";
  char reply[32];
  names::ask(g_sock, kReq, sizeof kReq - 1, reply, sizeof reply);  // without the list it goes on as before
}

void record_cache() {
  if (!g_record || g_cache_covered) return;
  TableWrite w;
  g_cache_covered = true;
  for (int i = 0; i < g_nmaps; ++i) {
    const Map& m = g_maps[i];
    if (!m.cache) continue;
    const uint64_t fe = file_end(m);
    for (uint64_t a = m.addr; a < m.addr + vm::round_up(m.size); a += vm::kPage) {
      uint8_t* st = state(m, a);
      if (*st) continue;
      *st = static_cast<uint8_t>(0x80 | kKept | m.prot);
      if (a < fe) mprotect(reinterpret_cast<void*>(a), (a + vm::kPage < fe ? a + vm::kPage : fe) - a, PROT_NONE);
    }
  }
}

void reset() {
  TableWrite w;
  g_nmaps = 0;
  g_nfiles = 0;
  g_pool_used = 0;
}

void drop_files() {
  if (!g_on) return;
  TableWrite w;
  for (int i = 0; i < g_nmaps;) {
    if (g_maps[i].cache) ++i;
    else remove_at(i);
  }
}

void after_fork() {
  g_owner.store(0, std::memory_order_relaxed);
  g_busy.clear(std::memory_order_release);
  g_table_owner.store(0, std::memory_order_relaxed);
  g_table.clear(std::memory_order_release);
  if (g_seq.load(std::memory_order_relaxed) & 1) g_seq.fetch_add(1, std::memory_order_relaxed);
}

void add_mapping(uint64_t addr, uint64_t size, uint64_t file_off, int prot, int fd, const char* host_path) {
  if (!g_on || !size) return;
  TableWrite w;
  if (!add(addr, size, file_off, prot, false, true, fd, host_path)) fatal("lazy: too many cache mappings");
}

void remap(uint64_t addr, uint64_t size, uint64_t file_off, int prot, int fd) {
  if (!g_on) return;
  TableWrite w;
  int i = find(addr);
  if (i < 0) return;
  Map& m = g_maps[i];
  for (uint64_t a = addr, hi = vm::round_up(addr + size); a < hi && a < m.addr + vm::round_up(m.size); a += vm::kPage)
    *state(m, a) = 0;
  (void)file_off;
  cover(m, prot, fd);
}

void map_file(uint64_t addr, uint64_t len, uint64_t off, int prot, bool shared, int fd) {
  if (!g_on) return;
  char p[path::kMax];
  uint64_t size;
  if (!lazy_fd(fd, p, &size) || off >= size) return;
  const uint64_t in_file = size - off < len ? size - off : len;
  int own = open(p, O_RDONLY | O_CLOEXEC);
  if (own < 0) return;
  bool ok;
  {
    TableWrite w;
    ok = add(addr, in_file, off, prot, shared, false, own, p);
  }
  close(own);
  if (!ok) fetch_range(p, off, in_file, size);  // the tables are full: fetched now
}

void before_read(int fd, int64_t off, uint64_t len) {
  if (!g_on || !len) return;
  char p[path::kMax];
  uint64_t size;
  if (!lazy_fd(fd, p, &size)) return;
  if (off < 0 && (off = lseek(fd, 0, SEEK_CUR)) < 0) return;
  if (static_cast<uint64_t>(off) >= size) return;
  fetch_range(p, static_cast<uint64_t>(off), len, size);
  note_use(p, static_cast<uint64_t>(off), len, size);
}

bool partial(const char* host_path) {
  struct stat st;
  // Record mode: a large one comes in pieces when it is played back, so its pages are covered.
  if (g_record)
    return lazy_file(host_path) && stat(host_path, &st) == 0 && S_ISREG(st.st_mode) &&
           static_cast<uint64_t>(st.st_size) > kWhole;
  return g_on && lazy_file(host_path) && stat(host_path, &st) == 0 && S_ISREG(st.st_mode) &&
         static_cast<uint64_t>(st.st_size) > kWhole &&
         static_cast<uint64_t>(st.st_blocks) * 512 < static_cast<uint64_t>(st.st_size) &&
         has_hole(host_path, 0, static_cast<uint64_t>(st.st_size));
}

void fetch(const char* host_path, uint64_t off, uint64_t len) {
  struct stat st;
  if (g_on && len && stat(host_path, &st) == 0 && off < static_cast<uint64_t>(st.st_size)) {
    fetch_range(host_path, off, len, static_cast<uint64_t>(st.st_size));
    if (lazy_file(host_path)) note_use(host_path, off, len, static_cast<uint64_t>(st.st_size));
  }
}

void each_data(const char* host_path, uint64_t off, uint64_t len, void (*fn)(uint64_t, uint64_t, void*), void* ctx) {
  int fd = open(host_path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  for (uint64_t pos = off, end = off + len; pos < end;) {
    off_t d = lseek(fd, static_cast<off_t>(pos), SEEK_DATA);
    if (d < 0 || static_cast<uint64_t>(d) >= end) break;
    off_t h = lseek(fd, d, SEEK_HOLE);
    uint64_t stop = h < 0 || static_cast<uint64_t>(h) > end ? end : static_cast<uint64_t>(h);
    fn(static_cast<uint64_t>(d), stop - static_cast<uint64_t>(d), ctx);
    pos = stop > pos ? stop : end;
  }
  close(fd);
}

void map_code(uint64_t addr, uint64_t size, uint64_t off, int prot, bool tsd, const char* host_path) {
  if (!g_on || !size) return;
  int own = open(host_path, O_RDONLY | O_CLOEXEC);
  if (own < 0) return;
  bool ok;
  {
    TableWrite w;
    ok = add(addr, size, off, prot, false, false, own, host_path, tsd);
  }
  close(own);
  if (!ok && !g_record) fatal("lazy: too many mappings for %s", host_path);
}

void complete_signature(const char* host_path) {
  if (!partial(host_path)) {
    complete(host_path);
    return;
  }
  // The header, the load commands and the signature: what codesign_parse reads.
  fetch(host_path, 0, 32);
  int fd = open(host_path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  uint8_t h[32];
  bool done = false;
  if (pread(fd, h, sizeof h, 0) == static_cast<ssize_t>(sizeof h)) {
    uint32_t magic, ncmds, sizeofcmds;
    memcpy(&magic, h, 4);
    memcpy(&ncmds, h + 16, 4);
    memcpy(&sizeofcmds, h + 20, 4);
    if (magic == 0xFEEDFACF && sizeofcmds && sizeofcmds < (16u << 20)) {
      fetch(host_path, 32, sizeofcmds);
      std::vector<uint8_t> cmds(sizeofcmds);
      if (pread(fd, cmds.data(), sizeofcmds, 32) == static_cast<ssize_t>(sizeofcmds)) {
        done = true;
        for (uint32_t i = 0, at = 0; i < ncmds && at + 8 <= sizeofcmds; ++i) {
          uint32_t cmd, csize;
          memcpy(&cmd, &cmds[at], 4);
          memcpy(&csize, &cmds[at + 4], 4);
          if (csize < 8 || at + csize > sizeofcmds) break;
          if (cmd == 0x1D /* LC_CODE_SIGNATURE */ && csize >= 16) {
            uint32_t dataoff, datasize;
            memcpy(&dataoff, &cmds[at + 8], 4);
            memcpy(&datasize, &cmds[at + 12], 4);
            fetch(host_path, dataoff, datasize);
          }
          at += csize;
        }
      }
    }
  }
  close(fd);
  if (!done) complete(host_path);  // a universal binary, or one not understood: all of it
}

bool on_fault(uint64_t addr) {
  if (!g_on || held_here() || table_held_here()) return false;
  const uint64_t page = vm::round_down(addr);
  Map m{};
  if (!lookup(page, &m)) return false;
  if (!*state(m, page)) {
    // Another thread fetched the page, or gave it back, between this fault and this look: the
    // access goes again, once.
    static __thread uint64_t t_retried;
    if (t_retried != page && readable(page)) {
      t_retried = page;
      return true;
    }
    t_retried = 0;
    return g_record && unblock(m, page);
  }
  Hold hold;
  if (!lookup(page, &m)) return false;
  if (!*state(m, page)) return true;  // another thread fetched it while this one waited
  const uint64_t piece = m.cache ? kCachePiece : kPiece;
  const uint64_t foff = m.off + (page - m.addr), mend = m.off + m.size;
  uint64_t lo = foff & ~(piece - 1), hi = lo + piece;
  if (lo < m.off) lo = m.off;
  if (hi > mend) hi = mend;
  const char* file = g_files[m.file];
  uint64_t t0 = now_ms();
  // Record mode: the page alone is opened (the piece's others log their own first use).
  const uint64_t plo = foff & ~(kUsePage - 1), phi = plo + kUsePage < mend ? plo + kUsePage : mend;
  if (!g_record || has_hole(file, plo > m.off ? plo : m.off, phi)) {
    if (!need(file, lo, hi - lo)) return false;
  }
  if (g_record) {
    lo = plo > m.off ? plo : m.off;
    hi = phi;
  }
  int fd = open(file, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    logf("ikernel: lazy: open %s: %s", file, strerror(errno));
    return false;
  }
  {
    TableWrite w;
    // The mapping as it is now: the guest may have unmapped it while the piece came.
    int i = find(page);
    if (i < 0 || g_maps[i].file != m.file || g_maps[i].off + (page - g_maps[i].addr) != foff) {
      close(fd);
      return true;
    }
    m = g_maps[i];
    // The piece's pages that are still holes here, in runs of one protection.
    uint64_t alo = vm::round_down(m.addr + (lo - m.off)), ahi = vm::round_up(m.addr + (hi - m.off));
    if (alo < m.addr) alo = m.addr;
    if (ahi > m.addr + vm::round_up(m.size)) ahi = m.addr + vm::round_up(m.size);
    for (uint64_t a = alo; a < ahi;) {
      const uint8_t mark = *state(m, a);
      if (!mark) {
        a += vm::kPage;
        continue;
      }
      uint64_t b = a;
      while (b < ahi && *state(m, b) == mark) b += vm::kPage;
      const int prot = mark & 0x3F;
      const uint64_t end = m.addr + m.size, fe = file_end(m), to = b < fe ? b : fe;
      // Bytes past the mapping's own in its last page: zeros, as the loader left them.
      const bool tail = !m.shared && to > end;
      if (a < to && (mark & kKept)) {
        if (!give_back(a, to - a, prot)) break;
      } else if (a < to) {
        void* r = mmap(reinterpret_cast<void*>(a), to - a, m.tsd || tail ? prot | PROT_READ | PROT_WRITE : prot,
                       (m.shared ? MAP_SHARED : MAP_PRIVATE) | MAP_FIXED, fd, static_cast<off_t>(m.off + (a - m.addr)));
        if (r == MAP_FAILED) {
          logf("ikernel: lazy: map %s @%#llx: %s", file, (unsigned long long)a, strerror(errno));
          break;
        }
        if (tail) memset(reinterpret_cast<void*>(end > a ? end : a), 0, to - (end > a ? end : a));
        if (m.tsd && a < end) loader::rewrite_tpidrro(a, ((to < end ? to : end) - a) & ~3ull);
        if (m.tsd || tail) mprotect(r, to - a, prot);
      }
      for (uint64_t c = a; c < b; c += vm::kPage) *state(m, c) = 0;
      a = b;
    }
  }
  close(fd);
  memobj::bump_maps_gen();
  if (g_record) note_use(file, lo, hi - lo, m.off + m.size);
  ILOG(kLoad, "lazy: fetched %s @%llu+%llu for %#llx in %llu ms", file, (unsigned long long)lo,
       (unsigned long long)(hi - lo), (unsigned long long)addr, (unsigned long long)(now_ms() - t0));
  return true;
}

bool fill(uint64_t addr, uint64_t len) {
  if (!g_on || !len) return false;
  bool any = false;
  Map m{};
  for (uint64_t a = vm::round_down(addr), hi = vm::round_up(addr + len); a < hi; a += vm::kPage)
    if (lookup(a, &m) && *state(m, a) && on_fault(a)) any = true;
  return any;
}

bool fill_args(const uint64_t* a, int n) {
  if (!g_on) return false;
  bool any = false;
  Map m{};
  for (int i = 0; i < n; ++i) {
    if (!lookup(a[i], &m)) continue;
    // A pointer is often followed by its length.
    uint64_t len = i + 1 < n && a[i + 1] && a[i + 1] <= (16ull << 20) ? a[i + 1] : 1;
    if (fill(a[i], len)) any = true;
  }
  return any;
}

void after_protect(uint64_t addr, uint64_t len, int prot) {
  if (!g_on) return;
  TableWrite w;
  const uint64_t lo = vm::round_down(addr), hi = vm::round_up(addr + len);
  for (int i = lower(lo); i < g_nmaps && g_maps[i].addr < hi; ++i) {
    const Map& m = g_maps[i];
    const uint64_t end = m.addr + vm::round_up(m.size), fe = file_end(m);
    for (uint64_t a = lo > m.addr ? lo : m.addr; a < hi && a < end; a += vm::kPage) {
      if (g_record) *want(m, a) = static_cast<uint8_t>(0x80 | prot);
      uint8_t* s = state(m, a);
      if (!*s) continue;
      *s = static_cast<uint8_t>(0x80 | (*s & kKept) | prot);
      mprotect(reinterpret_cast<void*>(a), (a + vm::kPage < fe ? a + vm::kPage : fe) - a, PROT_NONE);
    }
  }
}

void forget(uint64_t addr, uint64_t len) {
  if (!g_on || !len) return;
  TableWrite w;
  carve(vm::round_down(addr), vm::round_up(addr + len));
}

void complete(const char* host_path) {
  if (!g_on || !lazy_file(host_path)) return;
  struct stat st;
  // Fetched whole: all of it is used.
  if (g_record && stat(host_path, &st) == 0 && S_ISREG(st.st_mode))
    note_use(host_path, 0, static_cast<uint64_t>(st.st_size), static_cast<uint64_t>(st.st_size));
  // A file with all its blocks has no hole: no need to look.
  if (stat(host_path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0 ||
      static_cast<uint64_t>(st.st_blocks) * 512 >= static_cast<uint64_t>(st.st_size))
    return;
  if (!has_hole(host_path, 0, static_cast<uint64_t>(st.st_size)) || held_here()) return;
  Hold hold;
  uint64_t t0 = now_ms();
  if (need(host_path, 0, static_cast<uint64_t>(st.st_size)))
    ILOG(kLoad, "lazy: fetched %s (%lld bytes) in %llu ms", host_path, (long long)st.st_size,
         (unsigned long long)(now_ms() - t0));
}

void opened(const char* host_path) {
  if (!g_on) return;
  struct stat st;
  if (stat(host_path, &st) == 0 && static_cast<uint64_t>(st.st_size) <= kWhole) complete(host_path);
}

}  // namespace idroid::lazy
