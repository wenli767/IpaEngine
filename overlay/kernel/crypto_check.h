// SPDX-License-Identifier: GPL-3.0-or-later

// iOS's test of its cryptography, /usr/libexec/cc_fips_test: launchd runs it at each start and waits for
// it. It runs whole until it has passed with this ikernel, this iOS and this processor; later starts run
// it with its own option --disable, which skips the tests and reports success. A test that fails is
// launchd's to handle, and runs whole again at the next start.
#pragma once

namespace idroid::crypto_check {

// A program takes over this process, its shared cache mapped: adds the option to cc_fips_test's
// arguments (malloc'd, as exec_image_impl has them) where the test has passed before.
void exec(const char* path, int& argc, char**& argv);
// This process ends with a wait status: 0 from a whole test is remembered.
void exit(int status);

}  // namespace idroid::crypto_check
