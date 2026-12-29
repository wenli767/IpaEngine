// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../kernel/ipa_perf.h"
#include "../../kernel/ipa_logging.h"

JNIEXPORT void JNICALL Java_dev_idroid_panel_RuntimeLogging_setQuiet(JNIEnv* env, jclass cls, jboolean quiet) {
  (void)env;
  (void)cls;
  static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
  static jboolean muted;
  static int previous_priority;
  pthread_mutex_lock(&log_lock);
  if (quiet && !muted) {
    previous_priority = ipa_set_log_priority(ANDROID_LOG_SILENT);
  } else if (!quiet && muted) {
    ipa_set_log_priority(previous_priority);
  }
  muted = quiet;
  pthread_mutex_unlock(&log_lock);
}

// Binds the Android producer to one boot. Hot paths drop telemetry during rotation.
static pthread_rwlock_t perf_lock = PTHREAD_RWLOCK_INITIALIZER;
static struct ipa_perf_header* perf_view;
static uint64_t perf_boot;
static struct ipa_perf_aggregate perf_display_aggregate[7];
static uint64_t perf_display_last[7];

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
  memset(perf_display_aggregate, 0, sizeof perf_display_aggregate);
  memset(perf_display_last, 0, sizeof perf_display_last);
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
    enum ipa_perf_partition partition = event < 20 ? IPA_META
        : ((event >= 32 && event <= 39) || event == 93 ? IPA_SUMMARY : IPA_ANDROID);
    ipa_perf_write(perf_view, partition, event, begin, end, source, a, b, c);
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

JNIEXPORT jlongArray JNICALL Java_dev_idroid_panel_PerformanceCapture_writerTarget(
    JNIEnv* env, jclass cls, jlong token) {
  (void)cls;
  uint64_t target[8];
  if (pthread_rwlock_tryrdlock(&perf_lock) != 0) return NULL;
  int ok = perf_view && (uint64_t)token == perf_view->boot &&
      ipa_perf_writer_snapshot(perf_view, target);
  pthread_rwlock_unlock(&perf_lock);
  if (!ok) return NULL;
  jlong vals[8];
  for (unsigned i = 0; i < 8; ++i) vals[i] = (jlong)target[i];
  jlongArray out = (*env)->NewLongArray(env, 8);
  if (out) (*env)->SetLongArrayRegion(env, out, 0, 8, vals);
  return out;
}

JNIEXPORT void JNICALL Java_dev_idroid_panel_PerformanceCapture_sampleSurfacePool(
    JNIEnv* env, jclass cls, jlong token) {
  (void)env;
  (void)cls;
  if (pthread_rwlock_tryrdlock(&perf_lock) != 0) return;
  if (perf_view && (uint64_t)token == perf_view->boot) {
    uint64_t pool[5];
    int available = ipa_perf_surface_snapshot(perf_view, pool);
    if (available > 0) {
      uint64_t now = ipa_perf_now();
      ipa_perf_write(perf_view, IPA_SUMMARY, 89, now, now, pool[0], pool[1], pool[2], pool[3]);
      ipa_perf_write(perf_view, IPA_SUMMARY, 90, now, now, 0, pool[4], 0, 0);
    } else if (available < 0) {
      ipa_perf_mark(perf_view, IPA_SUMMARY, 90, 0, 0, 1, 0);
    }
  }
  pthread_rwlock_unlock(&perf_lock);
}

static void perf_display(uint64_t token, uint64_t event, uint32_t generation, uint32_t seq,
                         uint64_t a, uint64_t b) {
  if (!token || pthread_rwlock_tryrdlock(&perf_lock) != 0) return;
  if (perf_view && perf_view->boot == token) {
    const uint64_t now = ipa_perf_now();
    ipa_perf_write(perf_view, IPA_DISPLAY, event, now, now, generation, seq, a, b);
    if (event >= 80 && event <= 83) {
      unsigned slot = (unsigned)(event - 80);
      uint64_t last = __atomic_exchange_n(&perf_display_last[slot], now, __ATOMIC_RELAXED);
      ipa_perf_aggregate(perf_view, &perf_display_aggregate[slot], now,
                         generation, event, last && now > last ? now - last : 0);
    }
  }
  pthread_rwlock_unlock(&perf_lock);
}
