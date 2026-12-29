// SPDX-License-Identifier: GPL-3.0-or-later
// Safe, order-preserving IPC rollback storage with no heap for <= 8 rights.
#include "../../overlay/kernel/inline_undo.h"
#include <cassert>
#include <vector>
#include <cstdio>

struct Right { int id; bool receive; };
using idroid::ipc_detail::InlineUndo;

int main() {
  InlineUndo<Right> rights;
  assert(rights.empty());
  int empty_called = 0;
  rights.reverse([&](const Right&) { ++empty_called; });
  assert(empty_called == 0);
  for (int n = 0; n <= 32; ++n) {
    InlineUndo<Right> tx;
    for (int i = 0; i < n; ++i) tx.push_back({i, (i % 3) == 1});
    assert(tx.empty() == (n == 0));
    assert(tx.n == static_cast<size_t>(n < 8 ? n : 8));
    assert(tx.overflow.size() == static_cast<size_t>(n > 8 ? n - 8 : 0));
    std::vector<int> visited;
    tx.reverse([&](const Right& r) { visited.push_back(r.id); });
    assert(visited.size() == static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) assert(visited[i] == n - i - 1);
    // Just as Mach receive rollback does: restore sends before receive rights.
    visited.clear();
    tx.reverse([&](const Right& r) { if (!r.receive) visited.push_back(r.id); });
    tx.reverse([&](const Right& r) { if (r.receive) visited.push_back(r.id); });
    for (size_t i = 1; i < visited.size(); ++i) {
      // Each category remains in reverse insertion order.
      if ((visited[i - 1] % 3 == 1) == (visited[i] % 3 == 1))
        assert(visited[i - 1] > visited[i]);
    }
    assert(visited.size() == static_cast<size_t>(n));
  }
  puts("IPC inline rollback ordering and overflow checks passed");
}
