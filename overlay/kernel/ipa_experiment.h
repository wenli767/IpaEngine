// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
namespace ipa_experiment {
inline uint64_t* status = nullptr;
inline void init() {
    const char* p = getenv("IPA_EXPERIMENT_STATUS");
    if (!p) return;
    int fd = open(p,O_RDWR|O_CLOEXEC);
    if(fd<0)return;
    void* m=mmap(nullptr,64,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    close(fd);
    if(m!=MAP_FAILED) status=static_cast<uint64_t*>(m);
}
inline bool enabled(const char* name) {const char* v=getenv(name);return v && !strcmp(v,"1");}
// Bit flags are monotonic; upper bits record stable failure categories.
inline constexpr uint64_t kNoIsland=1ull<<8, kWriteStub=1ull<<9, kWriteSite=1ull<<10,
 kPriorityDenied=1ull<<11, kPriorityOther=1ull<<12, kAdviceRejected=1ull<<13;
inline void mark(unsigned id,uint64_t bits) {
    if(status && id<8) __atomic_fetch_or(status+id,bits,__ATOMIC_RELAXED);
}
}
