// SPDX-License-Identifier: GPL-3.0-or-later

// kernel/plain_pages.h against a model that keeps every page, and with threads that mark and
// unmark pages of the same words.
#include <cstdio>
#include <random>
#include <set>
#include <thread>
#include <vector>

#include "../../kernel/plain_pages.h"

using namespace idroid;
using memobj::PlainPages;

static int fails;
static void check(bool ok, const char* what) {
  printf("  %-60s %s\n", what, ok ? "ok" : "FAIL");
  if (!ok) ++fails;
}

int main() {
  constexpr uint64_t P = vm::kPage;
  {
    static PlainPages p;
    const uint64_t a = vm::kHeapRangeLo;
    check(!p.all(a, a + P), "nothing is marked at the start");
    p.add(a, a + 3 * P);
    check(p.all(a, a + 3 * P) && p.all(a + P, a + 2 * P) && !p.all(a, a + 4 * P) && !p.all(a - P, a + P),
          "all of a range, not more");
    check(!p.all(a, a), "an empty range is not marked");
    p.forget(a + P + 5, a + P + 6);
    check(p.all(a, a + P) && !p.all(a + P, a + 2 * P) && p.all(a + 2 * P, a + 3 * P), "a byte takes its page's mark");
    p.add(vm::kGuestHiMax - P, vm::kGuestHiMax);
    check(p.all(vm::kGuestHiMax - P, vm::kGuestHiMax) && !p.all(vm::kGuestHiMax - P, vm::kGuestHiMax + P) &&
          !p.all(0, P), "the ends of the guest's memory");
    p.forget(0, ~0ull);
    check(!p.all(a, a + P) && !p.all(vm::kGuestHiMax - P, vm::kGuestHiMax), "everything forgotten");
  }
  {
    static PlainPages p;
    std::mt19937_64 r(7);
    std::set<uint64_t> model;
    constexpr uint64_t kSpan = 300;
    const uint64_t base = vm::kGuestLo + 1000 * P;
    bool same = true;
    int yes = 0;
    for (int i = 0; i < 200000 && same; ++i) {
      const uint64_t lo = r() % kSpan, hi = lo + 1 + r() % (r() % 8 ? 6 : 200);
      switch (r() % 3) {
        case 0:
          p.add(base + lo * P, base + hi * P);
          for (uint64_t k = lo; k < hi; ++k) model.insert(k);
          break;
        case 1:
          // To anywhere in the last page, and from anywhere in the first if that is another.
          p.forget(base + lo * P + (hi - lo > 1 ? r() % P : 0), base + (hi - 1) * P + 1 + r() % P);
          for (uint64_t k = lo; k < hi; ++k) model.erase(k);
          break;
        default: {
          bool want = true;
          for (uint64_t k = lo; k < hi && want; ++k) want = model.count(k) != 0;
          yes += want;
          same = p.all(base + lo * P, base + hi * P) == want;
        }
      }
    }
    check(same && yes > 1000, "200,000 changes and questions, as the model");
  }
  {
    static PlainPages p;
    std::vector<std::thread> threads;
    std::atomic<int> bad{0};
    for (uint64_t t = 0; t < 8; ++t)
      threads.emplace_back([&, t] {  // each has every eighth page
        for (int i = 0; i < 20000; ++i) {
          const uint64_t at = vm::kHeapRangeLo + (t + 8 * static_cast<uint64_t>(i % 40)) * P;
          p.add(at, at + P);
          if (!p.all(at, at + P)) ++bad;
          p.forget(at, at + P);
          if (p.all(at, at + P)) ++bad;
        }
      });
    for (auto& t : threads) t.join();
    check(bad == 0, "eight threads in the same words");
  }
  printf("%s\n", fails ? "FAILED" : "ALL OK");
  return fails != 0;
}
