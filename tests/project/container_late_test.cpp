// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a lock that finds udisks other than the open left it: a LoopSetup or Unlock answered
// after Vermilion stopped waiting, whose doings are found by the file's name and locked, so nothing
// is left attached or unlocked, whatever the caller then does; a cleartext that holds no file
// system, locked all the same; and a loop that no longer shows this file, never detached.

#include <glib.h>

#include <string>
#include <thread>

#include "container_fixture.h"

namespace {

using container_test::ContainerTest;
using container_test::kPassphrase;

// The client waits a second; the fake answers half a second after that.
constexpr int kWaitMs = 1000;
constexpr int kLateMs = 1500;
const std::string kOpened = "LoopSetup Unlock SetAutoclear SetLabel Mount";

class ContainerLateTest : public ContainerTest {
protected:
    void SetUp() override {
        ContainerTest::SetUp();
        GDBusConnection* bus = fake_->connect();
        ASSERT_NE(bus, nullptr);
        client_.emplace(bus, kWaitMs);
        g_object_unref(bus);
    }
};

TEST_F(ContainerLateTest, AnUnlockAnsweredLateIsLockedOnceUdisksHasDoneIt) {
    fake_udisks::Script script;
    script.unlock_ms = kLateMs;
    vermilion::OpenOutcome outcome = open_sparse(script);
    EXPECT_FALSE(outcome);
    EXPECT_EQ(outcome.message, "Could not open " + file_ + ": " + vermilion::kUdisksTimedOutReason);
    // The Lock waits in udisks behind the Unlock, then the loop found by its file is detached.
    EXPECT_EQ(methods(), "LoopSetup Unlock Lock Delete");
    g_usleep((kLateMs - kWaitMs + 200) * 1000); // past the end of the Unlock in any case
    expect_nothing_attached();
}

// Pass 3, R-1: an Unlock that outlasts three of the client's timeouts. The Lock after it waits for
// udisks' answer however long it takes, so the open returns only once it is locked and says only
// why it failed; the caller may then let go of its connection, with which udisks drops held calls.
TEST_F(ContainerLateTest, AnUnlockLaterThanEveryTimeoutIsLockedBeforeTheOpenReturns) {
    constexpr int kQuickMs = 300;
    GDBusConnection* bus = fake_->connect();
    ASSERT_NE(bus, nullptr);
    client_.emplace(bus, kQuickMs);
    g_object_unref(bus);
    fake_udisks::Script script;
    script.unlock_ms = 3 * kQuickMs + 700;
    const vermilion::OpenOutcome outcome = open_sparse(script);
    EXPECT_FALSE(outcome);
    EXPECT_EQ(outcome.message, "Could not open " + file_ + ": " + vermilion::kUdisksTimedOutReason);
    client_.reset();
    g_usleep(1000 * 1000); // past the end of the Unlock in any case
    EXPECT_EQ(methods(), "LoopSetup Unlock Lock Delete");
    EXPECT_FALSE(fake_->has(fake_udisks::kBlocks + "dm_2d0"));
}

// The session calls udisks on a reference of its own to the connection: the caller's client may go.
TEST_F(ContainerLateTest, ASessionLocksAfterItsCallersClientIsGone) {
    vermilion::OpenOutcome opened = open_sparse();
    ASSERT_TRUE(opened) << opened.message;
    client_.reset();
    const vermilion::LockReport report = vermilion::lock_container(*opened.session);
    EXPECT_TRUE(report.locked) << report.reason;
    EXPECT_EQ(methods(), kOpened + " Unmount Lock");
    EXPECT_FALSE(fake_->has(fake_udisks::kBlocks + "dm_2d0"));
}

TEST_F(ContainerLateTest, ALoopSetUpLateIsFoundByItsFileAndDetached) {
    fake_udisks::Script script;
    script.loop_setup_ms = kLateMs;
    vermilion::OpenOutcome outcome = open_sparse(script);
    EXPECT_FALSE(outcome);
    EXPECT_EQ(outcome.message, "Could not open " + file_ + ": " + vermilion::kUdisksTimedOutReason);
    EXPECT_EQ(methods(), "LoopSetup Delete");
    expect_nothing_attached();
    g_usleep((kLateMs - kWaitMs + 200) * 1000); // the fake's late answer goes before it does
}

TEST_F(ContainerLateTest, ACleartextThatHoldsNoFileSystemIsLockedAllTheSame) {
    fake_udisks::Script script;
    script.cleartext_file_system = false; // random bytes inside: no Filesystem interface
    const vermilion::OpenOutcome refused = open_sparse(script);
    EXPECT_FALSE(refused);
    EXPECT_EQ(refused.message, "Could not open " + file_ + ": " + vermilion::kNotExt4Reason);
    EXPECT_EQ(methods(), "LoopSetup Unlock SetAutoclear Lock");
    expect_nothing_attached();
    // The same container unlocked outside Vermilion, as lock_outside() finds it.
    const std::string loop = fake_->add_loop(fake_udisks::bytes_of(file_));
    ASSERT_TRUE(client_->unlock(loop, kPassphrase));
    const vermilion::LockReport report = vermilion::lock_outside(*client_, file_);
    EXPECT_TRUE(report.locked) << report.reason;
    EXPECT_EQ(methods(), "LoopSetup Unlock SetAutoclear Lock Unlock Lock Delete");
    EXPECT_FALSE(fake_->has(loop));
    EXPECT_FALSE(fake_->has(fake_udisks::kBlocks + "dm_2d1"));
}

TEST_F(ContainerLateTest, ALoopIsDetachedOnlyWhileItShowsThisFile) {
    for (const bool readable : {true, false}) {
        mounted_at(readable ? 0 : 1);
        vermilion::OpenOutcome opened = open_sparse();
        ASSERT_TRUE(opened) << opened.message;
        const std::string loop = opened.session->loop();
        fake_->set_property(loop, "Loop", "Autoclear", g_variant_new_boolean(FALSE));
        // After Lock the loop shows another file (its number taken by another), or a BackingFile
        // that is not one path.
        const std::string other =
            readable ? fake_udisks::bytes_of("/elsewhere/other.madder") : "/x";
        fake_->before_next("Encrypted.Lock", [this, loop, other] {
            fake_->set_property(
                loop, "Loop", "BackingFile",
                g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, other.data(), other.size(), 1));
        });
        // The loop then goes by itself a moment later, which the lock waits for.
        std::thread goes([this, loop, readable] {
            if (readable) {
                g_usleep(300000);
                fake_->detach(loop);
            }
        });
        const vermilion::LockReport report = vermilion::lock_container(*opened.session);
        goes.join();
        EXPECT_TRUE(report.locked);
        EXPECT_EQ(report.reason, readable ? "" : vermilion::kUdisksAnswerReason);
        fake_->detach(loop);
    }
    EXPECT_EQ(methods(), kOpened + " Unmount Lock " + kOpened + " Unmount Lock");
}

} // namespace
