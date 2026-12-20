// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of an open container's password changed and set anew with the recovery key, by the real
// cryptsetup at a cheap cost: the header checked before each command and kept after it, wrong keys
// changing nothing, and a reset cut short finished. They fail without cryptsetup.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <optional>
#include <string>

#include "container_fixture.h"
#include "project/container_keys.h"
#include "project/recovery_key.h"

namespace {

using namespace container_test;
using ContainerKeysTest = ContainerTest;

TEST_F(ContainerKeysTest, ThePasswordChangesAndTheRecoveryKeySetsANewOne) {
    std::optional<vermilion::OpenOutcome> opened = open_sparse();
    ASSERT_TRUE(*opened) << opened->message;
    vermilion::ContainerSession& session = *opened->session;
    const std::string made = session.facts().header;
    const ChangeOutcome changed = change_password(session, kPassphrase, kNewPassword, rules_);
    ASSERT_TRUE(changed) << changed.message;
    EXPECT_NE(session.facts().header, made);
    EXPECT_EQ(session.facts().header, file_header());
    // The old password no longer opens slot 0; the recovery key as typed resets it.
    EXPECT_EQ(change_password(session, kPassphrase, kNewPassword, rules_).failure,
              ContainerFailure::WrongKey);
    g_autofree char* typed = g_ascii_strdown(vermilion::show_recovery_key(recovery_).c_str(), -1);
    const ChangeOutcome reset = reset_password(session, typed, kPassphrase, rules_);
    ASSERT_TRUE(reset) << reset.message;
    EXPECT_EQ(session.facts().header, file_header());
    EXPECT_FALSE(session.facts().needs_new_password);
    EXPECT_TRUE(vermilion::read_checked_header(session.fd(), rules_.floor, LuksSlots::Both, uuid_));
    EXPECT_EQ(change_password(session, kNewPassword, kPassphrase, rules_).failure,
              ContainerFailure::WrongKey);
    EXPECT_TRUE(change_password(session, kPassphrase, kNewPassword, rules_));
    EXPECT_EQ(methods(), "LoopSetup Unlock SetAutoclear SetLabel Mount"); // none for the keys
}

TEST_F(ContainerKeysTest, AKeyChangeRefusedLeavesTheHeaderAsItWas) {
    std::optional<vermilion::OpenOutcome> opened = open_sparse();
    ASSERT_TRUE(*opened) << opened->message;
    vermilion::ContainerSession& session = *opened->session;
    const std::string made = session.facts().header;
    const std::string where = "Could not change the password of " + file_ + ": ";
    EXPECT_EQ(change_password(session, kPassphrase, "short", rules_).message,
              vermilion::kPasswordRuleMessage);
    EXPECT_EQ(change_password(session, "a wrong password, 15+", kNewPassword, rules_).message,
              where + vermilion::kLuksWrongKeyReason);
    const ChangeOutcome typo = reset_password(session, "U", kNewPassword, rules_);
    EXPECT_EQ(typo.failure, ContainerFailure::WrongKey);
    EXPECT_EQ(typo.message, vermilion::kNotRecoveryKeyMessage);
    const ChangeOutcome wrong = reset_password(session, std::string(40, '7'), kNewPassword, rules_);
    EXPECT_EQ(wrong.message,
              "Could not reset the password of " + file_ + ": " + vermilion::kLuksWrongKeyReason);
    EXPECT_EQ(file_header(), made);
    EXPECT_EQ(session.facts().header, made);
    vermilion::KeyRules none = rules_;
    none.find_tool = [] {
        return vermilion::Result<vermilion::LuksTool>::err({vermilion::kNoCryptsetupReason});
    };
    EXPECT_EQ(change_password(session, kPassphrase, kNewPassword, none).message,
              where + vermilion::kNoCryptsetupReason);
    vermilion::KeyRules stricter = rules_; // the header is checked, not only compared
    stricter.floor = {64, 4};
    EXPECT_EQ(change_password(session, kPassphrase, kNewPassword, stricter).message,
              where + "its key slot 0 is weaker than Vermilion's own");
    EXPECT_EQ(file_header(), made);
    // A header written after the open is never read by cryptsetup, which would repair it.
    ASSERT_EQ(::pwrite(session.fd(), "x", 1, 20000), 1);
    EXPECT_EQ(change_password(session, kPassphrase, kNewPassword, rules_).message,
              where + vermilion::kHeaderChangedReason);
    EXPECT_EQ(reset_password(session, recovery_, kNewPassword, rules_).failure,
              ContainerFailure::Refused);
    EXPECT_EQ(file_header()[20000], 'x');
}

TEST_F(ContainerKeysTest, AResetCutShortIsFinishedWithTheRecoveryKey) {
    std::optional<vermilion::OpenOutcome> opened = open_sparse();
    ASSERT_TRUE(*opened) << opened->message;
    ASSERT_TRUE(vermilion::lock_container(*opened->session).locked);
    opened.reset();
    const int fd = ::open(file_.c_str(), O_RDWR | O_CLOEXEC);
    EXPECT_EQ(vermilion::LuksTool::find().value().kill_password(fd, recovery_).reason, "");
    ::close(fd);
    mounted_at(1);
    opened.emplace(
        vermilion::open_container(*client_, file_, ContainerKey::RecoveryKey, recovery_, rules_));
    ASSERT_TRUE(*opened) << opened->message;
    vermilion::ContainerSession& session = *opened->session;
    ASSERT_TRUE(session.facts().needs_new_password);
    EXPECT_EQ(change_password(session, kPassphrase, kNewPassword, rules_).message,
              "Could not change the password of " + file_ + ": " + vermilion::kResetCutShortReason);
    const ChangeOutcome reset = reset_password(session, recovery_, kNewPassword, rules_);
    ASSERT_TRUE(reset) << reset.message;
    EXPECT_FALSE(session.facts().needs_new_password);
    EXPECT_EQ(session.facts().header, file_header());
    EXPECT_TRUE(change_password(session, kNewPassword, kPassphrase, rules_));
}

} // namespace
