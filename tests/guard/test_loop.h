// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's tests waiting on their main loop (the thread's default context) for what a source
// or a fake tells them.

#pragma once

#include <glib.h>

#include <functional>

namespace guard_test {

// Runs the main loop until `done` holds or `timeout_ms` has passed; whether `done` held.
inline bool iterate_until(const std::function<bool()>& done, int timeout_ms) {
    const gint64 end = g_get_monotonic_time() + gint64{timeout_ms} * 1000;
    while (!done()) {
        if (g_get_monotonic_time() >= end) {
            return false;
        }
        if (!g_main_context_iteration(nullptr, FALSE)) {
            g_usleep(1000);
        }
    }
    return true;
}

// Runs the main loop for `ms`.
inline void iterate_for(int ms) {
    iterate_until([] { return false; }, ms);
}

} // namespace guard_test
