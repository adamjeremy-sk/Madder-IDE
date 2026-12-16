// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for crash recovery's real clock and its timer, on the main loop.

#include <glib.h>
#include <gtest/gtest.h>

#include "ui/recovery_clock.h"

namespace {

using vermilion::ui::RecoveryClock;

// What a timer did with its data.
struct Seen {
    int calls = 0;
    int frees = 0;
};

gboolean count_call(gpointer data) {
    ++static_cast<Seen*>(data)->calls;
    return G_SOURCE_REMOVE;
}

void count_free(gpointer data) {
    ++static_cast<Seen*>(data)->frees;
}

// Runs the main loop for `ms`.
void run_for(int ms) {
    const gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

TEST(RecoveryClockTest, ItsTimeIsTheMonotonicClock) {
    const RecoveryClock clock;
    const gint64 before = g_get_monotonic_time();
    const gint64 now = clock.now_us();
    EXPECT_GE(now, before);
    EXPECT_LE(now, g_get_monotonic_time());
}

TEST(RecoveryClockTest, ATimerIsCalledOnceAfterItsDelayAndItsDataFreed) {
    RecoveryClock clock;
    Seen seen;
    const gint64 start = clock.now_us();
    EXPECT_NE(clock.start(150, &count_call, &seen, &count_free), 0u);
    while (seen.calls == 0 && clock.now_us() - start < 5000000) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    EXPECT_GE(clock.now_us() - start, 149000);
    run_for(200);
    EXPECT_EQ(seen.calls, 1);
    EXPECT_EQ(seen.frees, 1);
}

TEST(RecoveryClockTest, AStoppedTimerIsNeverCalledAndItsDataFreedAtOnce) {
    RecoveryClock clock;
    Seen seen;
    clock.stop(clock.start(20, &count_call, &seen, &count_free));
    EXPECT_EQ(seen.frees, 1);
    run_for(60);
    EXPECT_EQ(seen.calls, 0);
    EXPECT_EQ(seen.frees, 1);
}

} // namespace
