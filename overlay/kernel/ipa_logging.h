// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef IPA_LOGGING_H
#define IPA_LOGGING_H

#if defined(__ANDROID__)
#include <android/log.h>
#include <dlfcn.h>

static inline int ipa_set_log_priority(int priority) {
  typedef int (*set_priority_fn)(int);
  set_priority_fn set_priority = (set_priority_fn)dlsym(RTLD_DEFAULT, "__android_log_set_minimum_priority");
  return set_priority ? set_priority(priority) : ANDROID_LOG_DEFAULT;
}
#endif

#endif
