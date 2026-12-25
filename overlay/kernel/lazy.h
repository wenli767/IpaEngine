// SPDX-License-Identifier: GPL-3.0-or-later

// Lazy store (docs/lazy-store.md in IpaEngine): the root's files may have holes, parts not
// fetched yet. When the store's socket (store.sock beside the root) is there at boot, the dyld
// cache's holes are mapped PROT_NONE; a fault in one asks the store for the piece around it,
// waits, and maps the piece from the file. Other files of the root: one up to 1 MiB is fetched
// whole when it is opened; a larger one in pieces, as it is read or as its mapping's holes are
// touched (as the cache's). Without the socket all of this does nothing.
//
// Record mode (store.record beside the root): the first use of each 16 KB page of the root's
// files and the cache is logged to store-use.log, a prefetch profile of what iOS used.
//
// The store's protocol, one request a connection: "need OFFSET LENGTH HOSTPATH\n" (decimal),
// answered "ok\n" once the file has data in that range, or "err ERRNO\n". "ahead NAME\n" starts
// fetching what a kind of program uses (NAME.profile beside the root), answered at once.
#pragma once
#include <cstdint>

namespace idroid::lazy {

// Checks for the store's socket; called before the cache is mapped.
void start();
bool enabled();
// This process becomes the program: a web view's process has the store fetch what web pages use.
void exec(const char* path);
// Record mode: the cache's pages with data are covered too. Called before the first program
// runs, once its thread can take faults.
void record_cache();

// A cache mapping was just made from fd: its holes become PROT_NONE until fetched.
void add_mapping(uint64_t addr, uint64_t size, uint64_t file_off, int prot, int fd, const char* host_path);
// The same mapping made again (a new process image): its holes are looked for again.
void remap(uint64_t addr, uint64_t size, uint64_t file_off, int prot, int fd);
// Before the cache is mapped again from scratch.
void reset();
// A new process image keeping the cache: the mappings of other files are gone.
void drop_files();
// In a forked child: no other thread is fetching.
void after_fork();

// A fault at addr: true if it was a hole, now fetched and mapped (the access goes again).
bool on_fault(uint64_t addr);
// Fetches every hole in [addr, addr + len) (a system call's buffer): true if any.
bool fill(uint64_t addr, uint64_t len);
// fill for a system call's arguments that point into the cache (a pointer's length is taken
// from the next argument when it looks like one): true when something was fetched.
bool fill_args(const uint64_t* a, int n);

// The guest changes protection or unmaps: holes keep PROT_NONE and remember the protection
// they get once fetched; unmapped ones are forgotten.
void after_protect(uint64_t addr, uint64_t len, int prot);
void forget(uint64_t addr, uint64_t len);

// A file of the root with holes is fetched whole. Dyld cache files and the Data volume
// (private/var) are left as they are.
void complete(const char* host_path);
// Before a file of the root is opened: complete when it is small.
void opened(const char* host_path);
// Before a read of len bytes from fd at off (-1: its position): the pieces it covers.
void before_read(int fd, int64_t off, uint64_t len);
// A mapping of fd at addr was just made: its holes become PROT_NONE until touched.
void map_file(uint64_t addr, uint64_t len, uint64_t off, int prot, bool shared, int fd);

// Executables. partial: a file of the root fetched in pieces (over 1 MiB, with holes).
bool partial(const char* host_path);
// The pieces of host_path covering [off, off + len).
void fetch(const char* host_path, uint64_t off, uint64_t len);
// fn(off, len, ctx) for each run of data in [off, off + len) of the file.
void each_data(const char* host_path, uint64_t off, uint64_t len, void (*fn)(uint64_t, uint64_t, void*), void* ctx);
// The loader mapped a segment at addr: its holes become PROT_NONE until touched; with tsd,
// each fetched piece gets rewrite_tpidrro.
void map_code(uint64_t addr, uint64_t size, uint64_t off, int prot, bool tsd, const char* host_path);
// What reading a program's code signature needs: its header, load commands and signature.
void complete_signature(const char* host_path);

}  // namespace idroid::lazy
