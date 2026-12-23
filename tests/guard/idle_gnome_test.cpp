// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the GNOME idle source against a fake Mutter on a private bus: the first idle time, the
// user-active watch as the only input after it, refusals and stops.

#include <gtest/gtest.h>

#include <gio/gio.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/idle_gnome.h"
#include "fake_mutter.h"
#include "idle_told.h"
#include "test_loop.h"

namespace {

using fake_mutter::Answer;
using fake_mutter::FakeMutter;
using guard_test::events_into;
using guard_test::iterate_for;
using guard_test::iterate_until;
using guard_test::Told;
using vermilion::GnomeIdleSource;
using vermilion::IdleSourceEvents;

constexpr std::int64_t kS = 1000 * 1000; // a second in microseconds
constexpr int kGapMs = 30;               // between a firing and the next watch

class GnomeIdleSourceTest : public ::testing::Test {
protected:
    void SetUp() override {
        bus_ = mutter_.connect();
        ASSERT_NE(bus_, nullptr);
    }

    void TearDown() override {
        source_.reset();
        if (bus_ != nullptr) {
            g_dbus_connection_close_sync(bus_, nullptr, nullptr);
            g_object_unref(bus_);
        }
    }

    // Starts the source, its next watch kGapMs after a firing, and waits for its answer.
    void start() {
        source_ = std::make_unique<GnomeIdleSource>(bus_, kGapMs);
        source_->start(events_into(told_));
        EXPECT_FALSE(told_.answered); // the answer never comes from inside start()
        ASSERT_TRUE(iterate_until([this] { return told_.answered; }, 5000));
    }

    std::int64_t last_input() const { return source_->last_input_us(g_get_monotonic_time()); }

    FakeMutter mutter_;
    GDBusConnection* bus_ = nullptr; // the source's session bus
    std::unique_ptr<GnomeIdleSource> source_;
    Told told_;
};

TEST_F(GnomeIdleSourceTest, StartsWithMuttersIdleTime) {
    const std::int64_t input = g_get_monotonic_time() - 60 * kS;
    mutter_.set_last_input(input);
    mutter_.serve();
    start();
    ASSERT_TRUE(told_.started) << told_.refusal;
    EXPECT_TRUE(source_->working());
    EXPECT_EQ(source_->kind(), vermilion::IdleKind::Gnome);
    // Asked before Mutter answers, in whole milliseconds: never later than the input by 1 ms.
    EXPECT_LE(last_input(), input + 1000);
    EXPECT_GE(last_input(), input - kS / 2);
}

TEST_F(GnomeIdleSourceTest, OnlyTheUserActiveWatchMovesTheLastInput) {
    mutter_.set_last_input(g_get_monotonic_time() - 60 * kS);
    mutter_.serve();
    start();
    ASSERT_TRUE(told_.started) << told_.refusal;
    EXPECT_EQ(mutter_.watches(), 1u);
    const std::int64_t fixed = last_input();
    // An inhibitor taken or dropped (a file copy, a music player) puts Mutter's idle time back to
    // zero without input: the last input stays.
    for (int change = 0; change < 5; ++change) {
        mutter_.inhibitors_changed();
        iterate_for(2 * kGapMs);
    }
    EXPECT_EQ(last_input(), fixed);
    for (int input = 0; input < 3; ++input) {
        const std::int64_t before = g_get_monotonic_time();
        ASSERT_TRUE(iterate_until([this] { return mutter_.watches() == 1; }, 5000)) << input;
        mutter_.user_active();
        ASSERT_TRUE(iterate_until([&] { return last_input() >= before; }, 5000)) << input;
        EXPECT_LE(last_input(), g_get_monotonic_time());
    }
    ASSERT_TRUE(iterate_until([this] { return mutter_.watches() == 1; }, 5000));
    EXPECT_EQ(mutter_.watch_calls(), 4);
    EXPECT_EQ(mutter_.calls(), 5); // and the one GetIdletime at the start
}

TEST_F(GnomeIdleSourceTest, SetsItsNextWatchNoSoonerThanItsGapAfterAFiring) {
    mutter_.set_last_input(g_get_monotonic_time() - 60 * kS);
    mutter_.serve();
    source_ = std::make_unique<GnomeIdleSource>(bus_, 300);
    source_->start(events_into(told_));
    ASSERT_TRUE(iterate_until([this] { return mutter_.watches() == 1; }, 5000));
    mutter_.user_active();
    const std::int64_t fired = g_get_monotonic_time();
    ASSERT_TRUE(iterate_until([this] { return mutter_.watches() == 1; }, 5000));
    EXPECT_GE(g_get_monotonic_time() - fired, 300 * 1000);
    // Removed when the source goes.
    source_.reset();
    EXPECT_TRUE(iterate_until([this] { return mutter_.watches() == 0; }, 5000));
}

TEST_F(GnomeIdleSourceTest, IsRefusedWhenMutterIsAbsentOrRefuses) {
    for (const bool present : {false, true}) {
        if (present) {
            mutter_.set_answer(Answer::Error);
            mutter_.serve();
        }
        told_ = Told{};
        start();
        EXPECT_FALSE(told_.started) << present;
        EXPECT_EQ(told_.refusal, "GNOME's idle monitor did not answer") << present;
        EXPECT_FALSE(source_->working()) << present;
        const int calls = mutter_.calls();
        iterate_for(5 * kGapMs);
        EXPECT_EQ(mutter_.calls(), calls) << "a refused source asks no more";
    }
}

// Mutter's name held by a program that never replies: refused once the call's time is up.
TEST_F(GnomeIdleSourceTest, IsRefusedWhenMutterNeverAnswers) {
    mutter_.set_answer(Answer::Hold);
    mutter_.serve();
    source_ = std::make_unique<GnomeIdleSource>(bus_, kGapMs, 200);
    source_->start(events_into(told_));
    ASSERT_TRUE(iterate_until([this] { return told_.answered; }, 5000));
    EXPECT_FALSE(told_.started);
    EXPECT_EQ(told_.refusal, "GNOME's idle monitor did not answer");
    EXPECT_EQ(mutter_.calls(), 1);
}

// gnome-shell busy under load: a watch it does not set is asked for again, twice, before the
// source stops; meanwhile the last input stays (the lock can only come sooner).
TEST_F(GnomeIdleSourceTest, AsksAgainTwiceForAWatchMutterDidNotSetBeforeItStops) {
    mutter_.set_last_input(g_get_monotonic_time() - 60 * kS);
    mutter_.serve();
    start();
    ASSERT_TRUE(told_.started) << told_.refusal;
    const int before = mutter_.watch_calls();
    mutter_.set_answer(Answer::Error);
    mutter_.user_active();
    ASSERT_TRUE(iterate_until([this] { return !told_.stopped.empty(); }, 5000));
    EXPECT_EQ(mutter_.watch_calls(), before + 3);
    EXPECT_EQ(told_.stopped, "GNOME's idle monitor stopped answering");
}

TEST_F(GnomeIdleSourceTest, KeepsWorkingWhenAWatchIsSetOnAskingAgain) {
    mutter_.set_last_input(g_get_monotonic_time() - 60 * kS);
    mutter_.serve();
    start();
    ASSERT_TRUE(told_.started) << told_.refusal;
    const int before = mutter_.watch_calls();
    mutter_.set_answer(Answer::Error);
    mutter_.user_active();
    ASSERT_TRUE(iterate_until([&] { return mutter_.watch_calls() == before + 1; }, 5000));
    mutter_.set_answer(Answer::Idle);
    ASSERT_TRUE(iterate_until([this] { return mutter_.watches() == 1; }, 5000));
    iterate_for(5 * kGapMs);
    EXPECT_TRUE(told_.stopped.empty()) << told_.stopped;
    EXPECT_TRUE(source_->working());
    const std::int64_t before_input = last_input();
    mutter_.user_active(); // the watch set on asking again counts input as before
    EXPECT_TRUE(iterate_until([&] { return last_input() > before_input; }, 5000));
}

TEST_F(GnomeIdleSourceTest, StopsWhenMutterLeavesAndMayBeDestroyedThen) {
    mutter_.set_last_input(g_get_monotonic_time() - 60 * kS);
    mutter_.serve();
    source_ = std::make_unique<GnomeIdleSource>(bus_, kGapMs);
    IdleSourceEvents events = events_into(told_);
    bool working_then = true;
    events.stopped = [&](const std::string& reason) {
        told_.stopped = reason;
        working_then = source_->working();
        source_.reset(); // inside its own callback
    };
    source_->start(std::move(events));
    ASSERT_TRUE(iterate_until([this] { return told_.answered; }, 5000));
    ASSERT_TRUE(told_.started) << told_.refusal;
    mutter_.leave();
    ASSERT_TRUE(iterate_until([this] { return !told_.stopped.empty(); }, 5000));
    EXPECT_EQ(told_.stopped, "GNOME's idle monitor stopped answering");
    EXPECT_FALSE(working_then);
    EXPECT_EQ(source_, nullptr);
    iterate_for(3 * kGapMs); // nothing of it is left in the main loop
}

} // namespace
