// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <utility>
#include <vector>

namespace idroid::ipc_detail {

// A message normally transfers only one or two rights. Avoid a process-local
// heap allocation while holding the cross-process IPC lock for those common
// copyout/rollback transactions. Overflow remains lossless and ordered.
template <class T, size_t Inline = 8>
struct InlineUndo {
  static_assert(Inline > 0, "inline capacity must be nonzero");
  T small[Inline]{};
  size_t n = 0;
  std::vector<T> overflow;

  bool empty() const { return n == 0 && overflow.empty(); }

  void push_back(const T& v) {
    if (n < Inline) small[n++] = v;
    else overflow.push_back(v);
  }

  template <class Fn>
  void reverse(Fn&& fn) const {
    for (auto it = overflow.rbegin(); it != overflow.rend(); ++it) fn(*it);
    for (size_t i = n; i > 0; --i) fn(small[i - 1]);
  }
};

}  // namespace idroid::ipc_detail
