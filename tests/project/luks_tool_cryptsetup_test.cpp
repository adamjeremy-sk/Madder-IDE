// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the tool against the real cryptsetup at a cheap cost, on a file's descriptor: a
// container made, its recovery key added, its password changed and reset, with the header check
// passing after every command, and wrong keys told apart and changing nothing. They fail, rather
// than skip, without cryptsetup.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/hash_key.h"
#include "project/container_name.h"
#include "project/luks_header.h"
#include "project/luks_tool.h"
#include "project_test_util.h"

namespace {

using vermilion::LuksOutcome;
using vermilion::LuksRun;
using vermilion::LuksSlots;

const vermilion::ContainerCost kCheapCost{32, 4, 4};
constexpr vermilion::LuksFloor kCheapFloor{32, 4};
const std::string kPassword = "correct horse battery staple";
const std::string kNewPassword = "a new password, long enough";
const std::string kRecoveryKey = "0123456789ABCDEFGHJKMNPQRSTVWXYZ01234567";

class LuksToolCryptsetup : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        auto found = vermilion::LuksTool::find();
        ASSERT_TRUE(found)
            << "cryptsetup is not installed: these tests need it (the package cryptsetup-bin)";
        tool_.emplace(std::move(found).value());
        make_file("c.madder", "");
        std::filesystem::resize_file(at("c.madder"), 17 * 1024 * 1024);
        fd_ = ::open(at("c.madder").c_str(), O_RDWR | O_CLOEXEC);
        ASSERT_GE(fd_, 0);
        const auto uuid = vermilion::make_container_uuid(vermilion::system_key_sources());
        ASSERT_TRUE(uuid);
        uuid_ = uuid.value();
    }

    void TearDown() override {
        ::close(fd_);
        FolderTest::TearDown();
    }

    // The first 32 KiB of the container, read through its descriptor.
    std::string header() const {
        std::string bytes(vermilion::kLuksHeaderBytes, '\0');
        EXPECT_EQ(::pread(fd_, bytes.data(), bytes.size(), 0), static_cast<ssize_t>(bytes.size()));
        return bytes;
    }

    // The header's sequence number: 8 bytes at 16, the highest first.
    std::uint64_t seqid() const {
        const std::string bytes = header();
        std::uint64_t value = 0;
        for (std::size_t i = 16; i < 24; ++i) {
            value = (value << 8) | static_cast<unsigned char>(bytes[i]);
        }
        return value;
    }

    // The offset of key slot `slot`'s area: the first "offset" after its name in the JSON text,
    // whose order and form the header check holds to.
    std::uint64_t area_offset(int slot) const {
        const std::string json = header().substr(vermilion::kLuksBinaryBytes).c_str();
        const std::size_t name = json.find("\"" + std::to_string(slot) + "\":{\"type\":\"luks2\"");
        const std::size_t offset = json.find("\"offset\":\"", name);
        return name == std::string::npos ? 0 : std::strtoull(&json[offset + 10], nullptr, 10);
    }

    vermilion::Result<vermilion::LuksHeader> check(LuksSlots expect) const {
        return vermilion::read_luks_header(fd_, at("c.madder"), kCheapFloor, expect);
    }

    // `run` is Done, the header check passes with `expect`, and the sequence number went up.
    void expect_done(const LuksRun& run, LuksSlots expect) {
        ASSERT_EQ(run.outcome, LuksOutcome::Done) << run.reason;
        const auto checked = check(expect);
        ASSERT_TRUE(checked) << checked.error().message;
        EXPECT_EQ(checked.value().uuid, uuid_);
        EXPECT_GT(seqid(), seqid_);
        seqid_ = seqid();
    }

    void make_both() {
        ASSERT_NO_FATAL_FAILURE(
            expect_done(tool_->format(fd_, uuid_, kPassword, kCheapCost), LuksSlots::Password));
        ASSERT_NO_FATAL_FAILURE(expect_done(
            tool_->add_key(fd_, vermilion::kRecoverySlot, kPassword, kRecoveryKey, kCheapCost),
            LuksSlots::Both));
    }

    std::optional<vermilion::LuksTool> tool_;
    int fd_ = -1;
    std::string uuid_;
    std::uint64_t seqid_ = 0;
};

TEST_F(LuksToolCryptsetup, EveryStepOfAContainersLifePassesTheHeaderCheck) {
    // The commands act on the descriptor: a file put at the name afterwards is left alone.
    ASSERT_EQ(::rename(at("c.madder").c_str(), at("moved.madder").c_str()), 0);
    make_file("c.madder", "not the container");
    ASSERT_NO_FATAL_FAILURE(make_both());
    EXPECT_EQ(area_offset(0), 32768u);
    EXPECT_EQ(area_offset(1), 290816u);
    // luksChangeKey writes the new key slot 0 into a free area before it drops the old one.
    ASSERT_NO_FATAL_FAILURE(expect_done(
        tool_->change_password(fd_, kPassword, kNewPassword, kCheapCost), LuksSlots::Both));
    EXPECT_EQ(area_offset(0), 548864u);
    // A reset: slot 0 removed with the recovery key's proof, then made anew from it.
    ASSERT_NO_FATAL_FAILURE(
        expect_done(tool_->kill_password(fd_, kRecoveryKey), LuksSlots::RecoveryOnly));
    ASSERT_NO_FATAL_FAILURE(expect_done(
        tool_->add_key(fd_, vermilion::kPasswordSlot, kRecoveryKey, kPassword, kCheapCost),
        LuksSlots::Both));
    EXPECT_EQ(area_offset(0), 32768u);
    // The password set by the reset opens slot 0; the one before it no longer does.
    EXPECT_EQ(tool_->change_password(fd_, kNewPassword, kPassword, kCheapCost).outcome,
              LuksOutcome::WrongKey);
    ASSERT_NO_FATAL_FAILURE(expect_done(
        tool_->change_password(fd_, kPassword, kNewPassword, kCheapCost), LuksSlots::Both));
    EXPECT_EQ(text_of("c.madder"), "not the container");
}

TEST_F(LuksToolCryptsetup, WrongKeysAreToldApartAndChangeNothing) {
    ASSERT_NO_FATAL_FAILURE(make_both());
    const std::string before = header();
    struct Case {
        LuksRun run;
        LuksOutcome outcome;
    };
    const std::vector<Case> cases = {
        {tool_->change_password(fd_, kNewPassword, kPassword, kCheapCost), LuksOutcome::WrongKey},
        // Only slot 0's key counts as the old password.
        {tool_->change_password(fd_, kRecoveryKey, kNewPassword, kCheapCost),
         LuksOutcome::WrongKey},
        // Slot 0's own key is no proof for its removal; nor is a wrong one, nor none at all.
        {tool_->kill_password(fd_, kPassword), LuksOutcome::WrongKey},
        {tool_->kill_password(fd_, kNewPassword), LuksOutcome::WrongKey},
        {tool_->kill_password(fd_, ""), LuksOutcome::Failed},
        {tool_->add_key(fd_, vermilion::kRecoverySlot, kPassword, kNewPassword, kCheapCost),
         LuksOutcome::Failed},
    };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        EXPECT_EQ(cases[i].run.outcome, cases[i].outcome) << i << ": " << cases[i].run.reason;
        EXPECT_FALSE(cases[i].run.reason.empty()) << i;
    }
    EXPECT_TRUE(header() == before) << "a refused command changed the header";
    EXPECT_TRUE(check(LuksSlots::Both));
}

} // namespace
