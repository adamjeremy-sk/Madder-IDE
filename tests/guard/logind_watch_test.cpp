// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's sleep and shutdown watch against the fake logind: one delay lock per
// operation, held until released, taken again after the operation, and signals only from logind.

#include "apps/madder-guard/logind_watch.h"

#include <gio/gio.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "fake_logind.h"
#include "project/system_bus.h"
#include "test_loop.h"

namespace {

using guard_test::iterate_for;
using guard_test::iterate_until;
using madder::LogindOperation;
using madder::LogindWatch;

class LogindWatchTest : public ::testing::Test {
protected:
    void SetUp() override {
        bus_ = fake_.connect();
        ASSERT_NE(bus_, nullptr);
    }

    void TearDown() override {
        watch_.reset();
        g_clear_object(&bus_);
    }

    // Makes and starts the watch (its events go into told_) and waits until it holds both locks.
    void start(bool wait = true) {
        watch_ = std::make_unique<LogindWatch>(
            bus_,
            madder::LogindWatchEvents{[this](LogindOperation operation) {
                                          told_.push_back(std::string("preparing ") +
                                                          madder::logind_operation_word(operation));
                                      },
                                      [this](LogindOperation operation, const std::string& reason) {
                                          told_.push_back(std::string("not held ") +
                                                          madder::logind_operation_word(operation) +
                                                          ": " + reason);
                                      },
                                      [this](LogindOperation operation) {
                                          over_.push_back(madder::logind_operation_word(operation));
                                      }},
            1000, retry_ms_);
        watch_->start();
        if (wait) {
            ASSERT_TRUE(iterate_until(
                [this] {
                    return watch_->held(LogindOperation::Sleep) &&
                           watch_->held(LogindOperation::Shutdown) &&
                           fake_.open_locks("sleep") == 1 && fake_.open_locks("shutdown") == 1;
                },
                5000));
        }
    }

    // logind leaves the bus, and the bus has seen its connection close (until then a call may
    // still go to it).
    void logind_gone() {
        fake_.leave();
        ASSERT_TRUE(iterate_until(
            [this] {
                g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
                    bus_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "NameHasOwner", g_variant_new("(s)", madder::kLogindBusName),
                    G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
                gboolean has = TRUE;
                if (owned != nullptr) {
                    g_variant_get(owned, "(b)", &has);
                }
                return has == FALSE;
            },
            5000));
    }

    bool both_held() const {
        return watch_->held(LogindOperation::Sleep) && watch_->held(LogindOperation::Shutdown) &&
               fake_.open_locks("sleep") == 1 && fake_.open_locks("shutdown") == 1;
    }

    // How many Inhibit calls of `what` came.
    int asked(const std::string& what) const {
        int count = 0;
        for (const fake_logind::Inhibit& inhibit : fake_.inhibits()) {
            count += inhibit.what == what ? 1 : 0;
        }
        return count;
    }

    fake_logind::FakeLogind fake_;
    GDBusConnection* bus_ = nullptr;
    int retry_ms_ = madder::kLogindRetryMs;
    std::unique_ptr<LogindWatch> watch_;
    std::vector<std::string> told_;
    std::vector<std::string> over_; // the operations told as over
};

TEST_F(LogindWatchTest, TakesOneDelayLockPerOperationNeverOneOfBoth) {
    fake_.refuse_inhibit("sleep:shutdown", "org.freedesktop.DBus.Error.AccessDenied",
                         "Permission denied");
    start();
    ASSERT_EQ(fake_.inhibits().size(), 2u);
    for (const fake_logind::Inhibit& inhibit : fake_.inhibits()) {
        EXPECT_TRUE(inhibit.what == "sleep" || inhibit.what == "shutdown") << inhibit.what;
        EXPECT_EQ(inhibit.who, "Madder IDE");
        EXPECT_EQ(inhibit.why, "Locking encrypted projects");
        EXPECT_EQ(inhibit.mode, "delay");
    }
    EXPECT_TRUE(watch_->held(LogindOperation::Sleep));
    EXPECT_TRUE(watch_->held(LogindOperation::Shutdown));
    EXPECT_TRUE(told_.empty());
}

// Each operation, with the signal logind sends for it and the word of its lock.
struct Operation {
    LogindOperation operation;
    const char* signal;
    const char* word;
    const char* other;
};

const Operation kOperations[] = {
    {LogindOperation::Sleep, "PrepareForSleep", "sleep", "shutdown"},
    {LogindOperation::Shutdown, "PrepareForShutdown", "shutdown", "sleep"},
};

TEST_F(LogindWatchTest, PassesPrepareOnAndHoldsTheLockUntilReleased) {
    for (const Operation& row : kOperations) {
        told_.clear();
        start();
        fake_.prepare(row.signal, true);
        ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000)) << row.word;
        EXPECT_EQ(told_, std::vector<std::string>{std::string("preparing ") + row.word});
        iterate_for(50);
        EXPECT_EQ(fake_.open_locks(row.word), 1) << "held until released";
        watch_->release(row.operation);
        EXPECT_FALSE(watch_->held(row.operation));
        EXPECT_TRUE(iterate_until([&] { return fake_.open_locks(row.word) == 0; }, 5000));
        EXPECT_EQ(fake_.open_locks(row.other), 1) << "the other lock stays";
        fake_.prepare(row.signal, false);
        watch_.reset();
        ASSERT_TRUE(iterate_until([&] { return fake_.open_locks(row.other) == 0; }, 5000));
    }
}

TEST_F(LogindWatchTest, TakesTheLockAgainAfterTheOperation) {
    for (const Operation& row : kOperations) {
        start();
        const int before = asked(row.word);
        fake_.prepare(row.signal, true);
        ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
        watch_->release(row.operation);
        EXPECT_TRUE(over_.empty());
        fake_.prepare(row.signal, false);
        ASSERT_TRUE(iterate_until([&] { return watch_->held(row.operation); }, 5000)) << row.word;
        EXPECT_EQ(over_, std::vector<std::string>{row.word});
        EXPECT_EQ(asked(row.word), before + 1);
        EXPECT_TRUE(iterate_until([&] { return fake_.open_locks(row.word) == 1; }, 5000));
        watch_.reset();
        told_.clear();
        over_.clear();
    }
}

TEST_F(LogindWatchTest, KeepsALockNotYetReleasedForTheNextOperation) {
    start();
    fake_.prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
    fake_.prepare("PrepareForSleep", false); // logind went on after its 5 s, and the computer woke
    iterate_for(100);
    watch_->release(LogindOperation::Sleep); // the guard's lock finished late
    iterate_for(50);
    EXPECT_EQ(asked("sleep"), 1);
    EXPECT_EQ(fake_.open_locks("sleep"), 1);
    EXPECT_TRUE(watch_->held(LogindOperation::Sleep));
}

TEST_F(LogindWatchTest, KeepsItsLocksWhenReleasedOutsideAnOperation) {
    start();
    watch_->release(LogindOperation::Sleep);
    watch_->release(LogindOperation::Shutdown);
    iterate_for(50);
    EXPECT_EQ(fake_.open_locks("sleep"), 1);
    EXPECT_EQ(fake_.open_locks("shutdown"), 1);
}

TEST_F(LogindWatchTest, PassesTheShutdownOnOnceThoughLogindSendsItTwice) {
    start();
    fake_.prepare("PrepareForShutdownWithMetadata", true);
    fake_.prepare("PrepareForShutdown", true);
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
    iterate_for(100);
    EXPECT_EQ(told_, std::vector<std::string>{"preparing shutdown"});
}

TEST_F(LogindWatchTest, TellsOfARefusedLockAndStillPassesTheOperationOn) {
    fake_.refuse_inhibit("sleep", "org.freedesktop.DBus.Error.AccessDenied", "Permission denied");
    start(false);
    ASSERT_TRUE(iterate_until([this] { return fake_.open_locks("shutdown") == 1; }, 5000));
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 5000));
    EXPECT_EQ(told_, std::vector<std::string>{
                         "not held sleep: logind's Inhibit failed: Permission denied"});
    EXPECT_FALSE(watch_->held(LogindOperation::Sleep));
    fake_.prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return told_.size() == 2; }, 5000));
    EXPECT_EQ(told_.back(), "preparing sleep");
}

TEST_F(LogindWatchTest, TellsOfBothLocksWhenLogindIsNotThere) {
    logind_gone();
    start(false);
    ASSERT_TRUE(iterate_until([this] { return told_.size() == 2; }, 5000));
    std::sort(told_.begin(), told_.end());
    EXPECT_EQ(told_, (std::vector<std::string>{
                         std::string("not held shutdown: ") + madder::kNoLogindReason,
                         std::string("not held sleep: ") + madder::kNoLogindReason}));
}

TEST_F(LogindWatchTest, AsksAgainForARefusedLockUntilItIsHeldAndTellsOfItOnce) {
    fake_.refuse_inhibit("sleep", "org.freedesktop.DBus.Error.AccessDenied", "Permission denied");
    retry_ms_ = 50;
    start(false);
    ASSERT_TRUE(iterate_until([this] { return asked("sleep") >= 4; }, 5000));
    EXPECT_EQ(told_, std::vector<std::string>{
                         "not held sleep: logind's Inhibit failed: Permission denied"});
    fake_.accept_inhibit("sleep");
    ASSERT_TRUE(iterate_until([this] { return both_held(); }, 5000));
    const int asked_then = asked("sleep");
    iterate_for(300);
    EXPECT_EQ(asked("sleep"), asked_then); // held: asked no more
    EXPECT_EQ(told_.size(), 1u);
}

// Started while logind already prepares an operation (the guard restarted in the delay): logind
// refuses its lock and sent the Prepare signal before the watch listened.
TEST_F(LogindWatchTest, AnOperationAlreadyBeingPreparedAtItsStartIsPassedOnAtOnceAndOnce) {
    const char* in_progress = "org.freedesktop.login1.OperationInProgress";
    fake_.set_preparing("sleep", true);
    fake_.refuse_inhibit("sleep", in_progress, "The operation is already running");
    fake_.set_preparing("shutdown", true); // read from the property alone
    fake_.refuse_inhibit("shutdown", "org.freedesktop.DBus.Error.AccessDenied", "Denied");
    start(false);
    ASSERT_TRUE(iterate_until([this] { return told_.size() >= 3; }, 3000));
    iterate_for(300);
    EXPECT_EQ(std::count(told_.begin(), told_.end(), "preparing sleep"), 1);
    EXPECT_EQ(std::count(told_.begin(), told_.end(), "preparing shutdown"), 1);
    EXPECT_FALSE(watch_->held(LogindOperation::Sleep));
    fake_.set_preparing("sleep", false);
    fake_.accept_inhibit("sleep");
    fake_.prepare("PrepareForSleep", false);
    EXPECT_TRUE(iterate_until([this] { return watch_->held(LogindOperation::Sleep); }, 3000));
}

// logind refuses the lock while it prepares the operation, as its property then says: the
// refusal, which comes first, is the operation, not a lock to tell of and ask for again.
TEST_F(LogindWatchTest, AnInhibitRefusedAsAlreadyRunningIsTheOperationBeingPrepared) {
    fake_.set_preparing("shutdown", true);
    fake_.refuse_inhibit("shutdown", "org.freedesktop.login1.OperationInProgress", "Running");
    start(false);
    ASSERT_TRUE(iterate_until([this] { return !told_.empty(); }, 3000));
    iterate_for(300);
    EXPECT_EQ(told_, std::vector<std::string>{"preparing shutdown"});
}

TEST_F(LogindWatchTest, HoldsNoLockOnceItsBusHasClosed) {
    start();
    g_dbus_connection_close_sync(bus_, nullptr, nullptr);
    EXPECT_FALSE(watch_->held(LogindOperation::Sleep));
    EXPECT_FALSE(watch_->held(LogindOperation::Shutdown));
}

TEST_F(LogindWatchTest, TakesTheLocksItLacksAtOnceWhenLogindComesBack) {
    logind_gone();
    retry_ms_ = 60 * 1000; // no retry within the test: only logind's return takes them
    start(false);
    ASSERT_TRUE(iterate_until([this] { return told_.size() == 2; }, 5000));
    fake_.come_back();
    EXPECT_TRUE(iterate_until([this] { return both_held(); }, 5000));
}

TEST_F(LogindWatchTest, HearsPrepareOnlyFromLogind) {
    start();
    GDBusConnection* stranger = fake_.connect();
    ASSERT_NE(stranger, nullptr);
    g_dbus_connection_emit_signal(stranger, nullptr, madder::kLogindPath, madder::kLogindManager,
                                  "PrepareForSleep", g_variant_new("(b)", TRUE), nullptr);
    g_dbus_connection_emit_signal(stranger, nullptr, madder::kLogindPath, madder::kLogindManager,
                                  "PrepareForSleep", g_variant_new("(b)", FALSE), nullptr);
    g_dbus_connection_flush_sync(stranger, nullptr, nullptr);
    iterate_for(200);
    EXPECT_TRUE(told_.empty());
    EXPECT_EQ(asked("sleep"), 1);
    g_object_unref(stranger);
}

TEST_F(LogindWatchTest, ItsLocksGoWithItEvenFromInsideItsOwnEvent) {
    start();
    watch_.reset();
    EXPECT_TRUE(iterate_until(
        [this] { return fake_.open_locks("sleep") == 0 && fake_.open_locks("shutdown") == 0; },
        5000));
    watch_ = std::make_unique<LogindWatch>(
        bus_, madder::LogindWatchEvents{[this](LogindOperation) { watch_.reset(); }, {}, {}}, 1000);
    watch_->start();
    ASSERT_TRUE(iterate_until([this] { return fake_.open_locks("sleep") == 1; }, 5000));
    fake_.prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return watch_ == nullptr; }, 5000));
    EXPECT_TRUE(iterate_until([this] { return fake_.open_locks("sleep") == 0; }, 5000));
}

} // namespace
