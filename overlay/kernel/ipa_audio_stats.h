// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ipa_perf_guest.h"

namespace idroid::hostlink {
// Owned by the single speaker link thread. Never sample PCM contents.
// Cumulative totals survive rate limiting of individual anomaly timestamps.
struct AudioStats {
  uint64_t last = 0, next = 0, packets = 0, bytes = 0, dropped = 0;
  uint64_t last_reported = 0;
  uint64_t peak = 0, blocked = 0, suppressed = 0, budget = 20, sent = 0;
  uint64_t generation = 0, sent_pcm = 0, pending_pcm = 0;
  uint64_t drop_no_client = 0, drop_backlog = 0, drop_disconnected = 0;
  // Connection-scoped counters are reset on accept and finalized on disconnect.
  // They let Android's peer/track lifecycle join only the same socket lifetime.
  uint64_t connection = 0, connection_received = 0, connection_sent = 0;
  uint64_t connection_backlog = 0, connection_disconnect = 0;
  void begin_connection(uint64_t id) {
    connection = id;
    connection_received = connection_sent = connection_backlog = connection_disconnect = 0;
  }
  void finish_connection() { totals(); connection = 0; }

  void event(uint64_t kind, uint64_t a, uint64_t b) {
    if (!performance::ring) return;
    if (!budget) { ++suppressed; return; }
    --budget;
    performance::mark(96, kind, a, b);
  }
  void totals() {
    performance::mark(96, 1, packets, bytes);
    performance::mark(96, 2, dropped, peak);
    performance::mark(96, 3, blocked, suppressed);
    performance::mark(96, 9, sent, 0);
    if (generation) {
      ipa_perf_mark(performance::ring, IPA_GUEST, 128, generation, bytes, sent_pcm, pending_pcm);
      ipa_perf_mark(performance::ring, IPA_GUEST, 129, generation,
                    drop_no_client, drop_backlog, drop_disconnected);
      if (connection) {
        ipa_perf_mark(performance::ring, IPA_GUEST, 135, connection,
                      connection_received, connection_sent, pending_pcm);
        ipa_perf_mark(performance::ring, IPA_GUEST, 136, connection,
                      connection_backlog, connection_disconnect, generation);
      }
    }
  }
  void receive(uint64_t size, size_t pending, bool accepted, bool connected) {
    if (!performance::ring) return;
    const uint64_t now = ipa_perf_now();
    if (last && now - last >= 20000000) event(4, now - last, pending);
    last = now;
    ++packets;
    bytes += size;
    if (connected) connection_received += size;
    if (!accepted) {
      dropped += size;
      if (connected) { drop_backlog += size; connection_backlog += size; }
      else drop_no_client += size;
      event(connected ? 5 : 6, size, pending);
    }
    if (pending > peak) peak = pending;
    if (now >= next) {
      totals();
      budget = 20;
      next = now + 1000000000;
    }
  }
};

}  // namespace idroid::hostlink
