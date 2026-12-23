// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a display's opening on a thread of its own: its answer comes on the thread that asked,
// from its main loop, never on the opening's own thread.

#include "apps/vermilion-guard/off_loop_open.h"

#include <glib.h>
#include <gtest/gtest.h>

#include <atomic>
#include <memory>

#include "test_loop.h"

namespace {

// An opening that ends while nobody runs the main loop: its answer waits for the loop, and comes
// on its thread (S3-O1).
TEST(OffLoopOpenTest, TheAnswerWaitsForTheLoopOfTheThreadThatAsked) {
    const auto opened = std::make_shared<std::atomic<bool>>(false);
    std::atomic<GThread*> told{nullptr};
    vermilion::OffLoopOpen open;
    open.start(
        [opened] {
            *opened = true;
            return vermilion::OpenedHandle{nullptr, 0, "refused at once"};
        },
        [](void*) {}, 60000, "too late",
        [&told](const vermilion::OpenedHandle& answer) {
            EXPECT_EQ(answer.refusal, "refused at once");
            told = g_thread_self();
        });
    while (!*opened) {
        g_usleep(1000);
    }
    g_usleep(100 * 1000); // the loop does not run: the opening's thread is done by now
    EXPECT_EQ(told.load(), nullptr);
    EXPECT_TRUE(guard_test::iterate_until([&told] { return told.load() != nullptr; }, 10000));
    EXPECT_EQ(told.load(), g_thread_self());
}

} // namespace
