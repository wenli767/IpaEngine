// SPDX-License-Identifier: GPL-3.0-or-later

// Makes the processor see new code. A flush of a page that is not in memory yet brings it there, so a
// large area with little code in it (WebKit's 512 MB for JavaScript) would take memory for all of it.
#pragma once

#include <cstdint>

namespace idroid::flush {

// Flushes the code of [lo, hi), a file-backed or shared mapping: only its pages that are in memory. A page that comes
// later is flushed by Linux.
void present(uint64_t lo, uint64_t hi);

}  // namespace idroid::flush
