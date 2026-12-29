// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
namespace ipa_experiment {
struct Outcome {
    uint64_t flags, attempted, activated, failed;
};
inline constexpr size_t kFeatures = 8;
inline constexpr size_t kBytes = sizeof(Outcome) * kFeatures;
static_assert(__atomic_always_lock_free(sizeof(uint64_t), nullptr),
              "experiment status must be lock-free in signal handlers");
inline Outcome* status = nullptr;
inline bool init() {
    const char* p = getenv("IPA_EXPERIMENT_STATUS");
    if (!p) return true; // ordinary non-boot helper
    int fd = open(p,O_RDWR|O_CLOEXEC);
    if(fd<0)return false;
    struct stat st{};
    void* m = MAP_FAILED;
    if (fstat(fd,&st)==0 && st.st_size==static_cast<off_t>(kBytes))
        m=mmap(nullptr,kBytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    close(fd);
    if(m==MAP_FAILED)return false;
    if(status) munmap(status,kBytes);
    status=static_cast<Outcome*>(m);
    return true;
}
inline bool enabled(const char* name) {const char* v=getenv(name);return v && !strcmp(v,"1");}
// Bit flags are monotonic; failure always takes precedence over activation.
inline constexpr uint64_t kNoIsland=1ull<<8, kWriteStub=1ull<<9, kWriteSite=1ull<<10,
 kPriorityDenied=1ull<<11, kPriorityOther=1ull<<12, kAdviceRejected=1ull<<13,
 kJitProtection=1ull<<14;
inline void mark(unsigned id,uint64_t bits) {
    if (!status || id>=kFeatures) return;
    auto& o=status[id];
    if(bits&1) __atomic_fetch_add(&o.attempted,1,__ATOMIC_RELAXED);
    if(bits&2) __atomic_fetch_add(&o.activated,1,__ATOMIC_RELAXED);
    if(bits&4) __atomic_fetch_add(&o.failed,1,__ATOMIC_RELAXED);
    __atomic_fetch_or(&o.flags,bits,__ATOMIC_RELEASE);
}
}
