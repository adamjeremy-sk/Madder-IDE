// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of LookLimit on a real main loop with looks of the tests' own (no window and no display):
// the look's answer, the time limit and what comes after either (LB-3).

#include <glib.h>
#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <vector>

#include "core/document_list.h"
#include "core/external_change.h"
#include "ui/look_limit.h"

namespace {

using vermilion::DocumentId;
using vermilion::FileLook;
using vermilion::ui::kLookLimitMs;
using vermilion::ui::LookLimit;

// Runs the main loop until `done` is true, for at most ten seconds.
bool pump_until(const std::function<bool()>& done) {
    const gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

// Runs the main loop for `ms` milliseconds.
void pump_for(int ms) {
    const gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// A look that keeps every `done` it is given, to answer later or never, and notes the documents.
struct HeldLook {
    std::vector<DocumentId> ids;
    std::vector<std::function<void(FileLook)>> answers;

    LookLimit::Look look() {
        return [this](DocumentId id, std::function<void(FileLook)> done) {
            ids.push_back(id);
            answers.push_back(std::move(done));
        };
    }
};

TEST(LookLimitTest, TheLimitIsFiveSeconds) {
    EXPECT_EQ(kLookLimitMs, 5000u);
}

TEST(LookLimitTest, AnAnswerWithinTheLimitIsHandedOn) {
    HeldLook held;
    LookLimit limit(held.look(), 2000);
    std::vector<FileLook> got;
    limit.start(7, [&got](FileLook look) { got.push_back(look); });
    EXPECT_EQ(held.ids, std::vector<DocumentId>{7});
    EXPECT_TRUE(got.empty());
    EXPECT_EQ(limit.waiting(), 1u);
    pump_for(20);
    ASSERT_EQ(held.answers.size(), 1u);
    held.answers[0](FileLook::Changed);
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Changed});
    EXPECT_EQ(limit.waiting(), 0u);
}

TEST(LookLimitTest, AnAnswerInsideTheCallArrivesAtOnce) {
    LookLimit limit([](DocumentId, std::function<void(FileLook)> done) { done(FileLook::Gone); },
                    30);
    std::vector<FileLook> got;
    limit.start(3, [&got](FileLook look) { got.push_back(look); });
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Gone});
    EXPECT_EQ(limit.waiting(), 0u);
    pump_for(80);
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Gone}); // no Unknown after the limit
}

TEST(LookLimitTest, NoAnswerGivesUnknownAfterTheLimit) {
    HeldLook held;
    LookLimit limit(held.look(), 100);
    std::vector<FileLook> got;
    const gint64 started = g_get_monotonic_time();
    limit.start(1, [&got](FileLook look) { got.push_back(look); });
    pump_for(30);
    EXPECT_TRUE(got.empty());
    ASSERT_TRUE(pump_until([&got] { return !got.empty(); }));
    const gint64 waited_us = g_get_monotonic_time() - started;
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Unknown});
    EXPECT_GE(waited_us, 100 * 1000);
    EXPECT_LT(waited_us, 3 * G_USEC_PER_SEC);
    EXPECT_EQ(limit.waiting(), 0u);
}

TEST(LookLimitTest, AnAnswerAfterTheLimitIsDropped) {
    HeldLook held;
    LookLimit limit(held.look(), 30);
    std::vector<FileLook> got;
    limit.start(1, [&got](FileLook look) { got.push_back(look); });
    ASSERT_TRUE(pump_until([&got] { return !got.empty(); }));
    ASSERT_EQ(held.answers.size(), 1u);
    held.answers[0](FileLook::Changed);
    pump_for(20);
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Unknown});
}

TEST(LookLimitTest, WithoutALookTheAnswerIsUnknownAtOnce) {
    LookLimit limit(LookLimit::Look(), 30);
    std::vector<FileLook> got;
    limit.start(1, [&got](FileLook look) { got.push_back(look); });
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Unknown});
    EXPECT_EQ(limit.waiting(), 0u);
    pump_for(60);
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Unknown});
}

TEST(LookLimitTest, EachLookHasItsOwnLimit) {
    HeldLook held;
    LookLimit limit(held.look(), 100);
    std::vector<FileLook> first;
    std::vector<FileLook> second;
    limit.start(1, [&first](FileLook look) { first.push_back(look); });
    limit.start(2, [&second](FileLook look) { second.push_back(look); });
    EXPECT_EQ(held.ids, (std::vector<DocumentId>{1, 2}));
    EXPECT_EQ(limit.waiting(), 2u);
    held.answers[1](FileLook::Same);
    EXPECT_EQ(second, std::vector<FileLook>{FileLook::Same});
    EXPECT_TRUE(first.empty());
    ASSERT_TRUE(pump_until([&first] { return !first.empty(); }));
    EXPECT_EQ(first, std::vector<FileLook>{FileLook::Unknown});
    EXPECT_EQ(second, std::vector<FileLook>{FileLook::Same});
}

TEST(LookLimitTest, ALateAnswerReachesNoOtherLook) {
    HeldLook held;
    LookLimit limit(held.look(), 30);
    std::vector<FileLook> first;
    std::vector<FileLook> second;
    limit.start(1, [&first](FileLook look) { first.push_back(look); });
    ASSERT_TRUE(pump_until([&first] { return !first.empty(); }));
    limit.start(2, [&second](FileLook look) { second.push_back(look); });
    held.answers[0](FileLook::Changed); // the first look's answer, too late
    EXPECT_TRUE(second.empty());
    EXPECT_EQ(limit.waiting(), 1u);
    held.answers[1](FileLook::Same);
    EXPECT_EQ(first, std::vector<FileLook>{FileLook::Unknown});
    EXPECT_EQ(second, std::vector<FileLook>{FileLook::Same});
}

TEST(LookLimitTest, AGoneLimitCallsNothing) {
    HeldLook held;
    auto limit = std::make_unique<LookLimit>(held.look(), 30);
    int calls = 0;
    limit->start(1, [&calls](FileLook) { ++calls; });
    limit.reset();
    pump_for(80);
    ASSERT_EQ(held.answers.size(), 1u);
    held.answers[0](FileLook::Same);
    EXPECT_EQ(calls, 0);
}

TEST(LookLimitTest, DoneMayDestroyTheLimit) {
    HeldLook held;
    auto limit = std::make_unique<LookLimit>(held.look(), 30);
    std::vector<FileLook> got;
    limit->start(1, [&got, &limit](FileLook look) {
        got.push_back(look);
        limit.reset();
    });
    ASSERT_TRUE(pump_until([&got] { return !got.empty(); }));
    EXPECT_EQ(limit, nullptr);
    held.answers[0](FileLook::Changed);
    pump_for(20);
    EXPECT_EQ(got, std::vector<FileLook>{FileLook::Unknown});
}

} // namespace
