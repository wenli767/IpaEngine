// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../kernel/ipa_perf.h"

// Binds the Android producer to one boot. Hot paths drop telemetry during rotation.
static pthread_rwlock_t perf_lock = PTHREAD_RWLOCK_INITIALIZER;
static struct ipa_perf_header* perf_view;
static uint64_t perf_boot;

static uint64_t perf_token(void) {
  return __atomic_load_n(&perf_boot, __ATOMIC_ACQUIRE);
}

JNIEXPORT jboolean JNICALL Java_dev_idroid_panel_PerformanceCapture_bind(
    JNIEnv* env, jclass cls, jstring path, jlong token) {
  (void)cls;
  const char* chars = path ? (*env)->GetStringUTFChars(env, path, NULL) : NULL;
  struct ipa_perf_header* next = ipa_perf_open(chars, (uint64_t)token);
  if (chars) (*env)->ReleaseStringUTFChars(env, path, chars);
  pthread_rwlock_wrlock(&perf_lock);
  if (perf_view) munmap(perf_view, IPA_PERF_SIZE);
  perf_view = next;
  __atomic_store_n(&perf_boot, next ? (uint64_t)token : 0, __ATOMIC_RELEASE);
  pthread_rwlock_unlock(&perf_lock);
  return next != NULL;
}

JNIEXPORT void JNICALL Java_dev_idroid_panel_PerformanceCapture_record(
    JNIEnv* env, jclass cls, jlong token, jint event, jlong begin, jlong end, jlong source,
    jlong a, jlong b, jlong c) {
  (void)env;
  (void)cls;
  if (pthread_rwlock_tryrdlock(&perf_lock) != 0) return;
  if (perf_view && (uint64_t)token == perf_view->boot) {
    ipa_perf_write(perf_view, event < 20 ? IPA_META : IPA_ANDROID, event, begin, end, source, a, b, c);
    if (event == 27 && end - begin > 50000000)
      ipa_perf_write(perf_view, IPA_INCIDENT, event, begin, end, source, a, b, c);
  }
  pthread_rwlock_unlock(&perf_lock);
}

JNIEXPORT jlong JNICALL Java_dev_idroid_panel_PerformanceCapture_process(
    JNIEnv* env, jclass cls, jlong token, jint pid, jlong ticks) {
  (void)env;
  (void)cls;
  if (pthread_rwlock_tryrdlock(&perf_lock) != 0) return 0;
  uint64_t id = perf_view && (uint64_t)token == perf_view->boot ? ipa_perf_identity(perf_view, pid, ticks) : 0;
  pthread_rwlock_unlock(&perf_lock);
  return (jlong)id;
}

static void perf_display(uint64_t token, uint64_t event, uint32_t generation, uint32_t seq,
                         uint64_t a, uint64_t b) {
  if (!token || pthread_rwlock_tryrdlock(&perf_lock) != 0) return;
  if (perf_view && perf_view->boot == token) ipa_perf_mark(perf_view, IPA_DISPLAY, event, generation, seq, a, b);
  pthread_rwlock_unlock(&perf_lock);
}
