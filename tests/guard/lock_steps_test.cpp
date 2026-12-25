// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the lock's blocking steps: the container's file known by device and inode, the
// container found again through the fake udisks, the rounds of looks and endings with fake
// finders and enders, and the words for a lock that waits.

#include "apps/vermilion-guard/lock_steps.h"

#include <gtest/gtest.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "lock_fixture.h"
#include "project/container_name.h"

namespace {

using guard_test::fake_scan;
using guard_test::fake_user;
using vermilion::Holders;
using Strings = std::vector<std::string>;

const std::string kOtherUuid = "11111111-2222-4333-8444-555555555555";

class LockStepsTest : public guard_test::LockTest {};

TEST_F(LockStepsTest, KnowsTheContainersFileByDeviceAndInode) {
    make_file("other.madder", "another");
    EXPECT_TRUE(vermilion::is_container_backing(container_.file, container_));
    EXPECT_TRUE(vermilion::is_container_backing(container_.file + " (deleted)", container_));
    EXPECT_FALSE(vermilion::is_container_backing(at("other.madder"), container_));
    EXPECT_FALSE(vermilion::is_container_backing(at("missing.madder"), container_));
    EXPECT_FALSE(vermilion::is_container_backing("", container_));
    make_link("link.madder", container_.file);
    EXPECT_TRUE(vermilion::is_container_backing(at("link.madder"), container_));
}

// "Locked" only on positive evidence (R1f-4): a container the login check could not stat() is
// known by the exact file udisks showed, and one deleted behind a linked folder by the kernel's
// name for it (links resolved).
TEST_F(LockStepsTest, KnowsAContainerWithoutItsInodeAndOneDeletedBehindALink) {
    auto unknown = container_;
    unknown.device = 0;
    unknown.inode = 0;
    EXPECT_TRUE(vermilion::is_container_backing(container_.file, unknown));
    EXPECT_FALSE(vermilion::is_container_backing(at("other.madder"), unknown));
    const auto found = vermilion::find_drive_now(*client_, unknown);
    ASSERT_TRUE(found.is_ok());
    EXPECT_EQ(found.value().loop, container_.loop);
    make_folder("real");
    make_link("linked", at("real"));
    auto linked = container_;
    linked.file = at("linked/0f3a7c1e.madder");
    g_autofree char* real = ::realpath(at("real").c_str(), nullptr);
    ASSERT_NE(real, nullptr);
    EXPECT_TRUE(
        vermilion::is_container_backing(std::string(real) + "/0f3a7c1e.madder (deleted)", linked));
    EXPECT_FALSE(
        vermilion::is_container_backing(std::string(real) + "/1b2c3d4e.madder (deleted)", linked));
}

TEST_F(LockStepsTest, LockDriveTriesAgainWhenUdisksCannotBeAsked) {
    const auto now = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(now.is_ok());
    fake_->drop_name();
    const auto attempt = vermilion::lock_drive(*client_, container_, now.value());
    EXPECT_EQ(attempt.kind, vermilion::LockAttempt::Kind::Busy) << attempt.message;
}

TEST_F(LockStepsTest, FindsTheContainerAgainThroughUdisks) {
    const auto now = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(now.is_ok());
    EXPECT_EQ(now.value().loop, container_.loop);
    EXPECT_EQ(now.value().cleartext, container_.cleartext);
    EXPECT_EQ(now.value().mount_points, Strings{mount_});
    EXPECT_EQ(now.value().device, makedev(252, 0));
    EXPECT_EQ(now.value().fs_uuids, Strings{guard_test::kFsUuid});
}

TEST_F(LockStepsTest, DerivesTheFileSystemsUuidFromTheLoopsLuksUuid) {
    const std::string luks = "1a2b3c4d-5b2d-4e8f-9a6c-1d2e3f405162";
    fake_->set_property(container_.loop, "Block", "IdUUID", g_variant_new_string(luks.c_str()));
    auto now = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(now.is_ok());
    EXPECT_EQ(now.value().fs_uuids,
              (Strings{vermilion::container_fs_uuid(luks), guard_test::kFsUuid}));
}

// The drive is locked elsewhere, and its loop still there or attached again: the project may be
// being opened, so the lock leaves the loop alone (R5-5).
TEST_F(LockStepsTest, LeavesALoopWithNothingUnlockedOverItAlone) {
    const auto before = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(client_->set_autoclear(container_.loop, false).is_ok()); // the loop stays
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    ASSERT_TRUE(client_->lock(container_.loop).is_ok());
    mark_calls();
    const auto now = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(now.is_ok());
    EXPECT_EQ(now.value().loop, "");
    for (const auto& drive : {before.value(), now.value()}) {
        const auto attempt = vermilion::lock_drive(*client_, container_, drive);
        EXPECT_EQ(attempt.kind, vermilion::LockAttempt::Kind::Locked);
        EXPECT_TRUE(attempt.gone);
    }
    EXPECT_EQ(calls_on(container_.loop), Strings{});
}

// The project is locked and opened again, on the same devices, while the lock ends programs: the
// new opening is not unmounted (R5-8).
TEST_F(LockStepsTest, UnmountsNoOpeningThatCameDuringTheEndings) {
    fake_udisks::Script script;
    script.mount_point = mount_;
    script.reuse_numbers = true;
    fake_->set_script(script);
    vermilion::LockTools tools = tools_->tools();
    vermilion::LockRequest made = request();
    made.container.opening = tools.opening_number(*client_, container_.cleartext);
    tools_->set_scans({fake_scan({fake_user(4000001, "make")}), fake_scan({})});
    tools.end_users = [this, end = tools.end_users](const auto& users, int grace_ms) {
        EXPECT_TRUE(client_->unmount(container_.cleartext).is_ok());
        EXPECT_TRUE(client_->lock(container_.loop).is_ok());
        EXPECT_EQ(unlocked_again().cleartext, container_.cleartext);
        mark_calls();
        return end(users, grace_ms);
    };
    const auto start = vermilion::start_lock(made, *client_, tools, 3);
    EXPECT_FALSE(start.failure);
    EXPECT_EQ(start.drive.loop, "");
    EXPECT_EQ(calls_on(container_.cleartext), Strings{});
}

TEST_F(LockStepsTest, NeverTakesALoopByItsNameAlone) {
    auto renamed = container_;
    renamed.loop = "/org/freedesktop/UDisks2/block_devices/loop7";
    // Another loop holds its file: another opening, which is no business of this one's lock (R4-1).
    EXPECT_EQ(vermilion::find_drive_now(*client_, renamed).value().loop, "");
    auto other = container_; // the loop holds another container now: another file and file system
    other.inode += 1;
    other.fs_uuid = kOtherUuid;
    const auto none = vermilion::find_drive_now(*client_, other);
    ASSERT_TRUE(none.is_ok());
    EXPECT_EQ(none.value().loop, "");
    EXPECT_EQ(none.value().mount_points, Strings{});
}

// The container's file renamed while it is open (or a folder above it): udisks keeps the old name
// until the loop's next change, then gives the new one, and no longer knows who attached it. The
// container is known by its loop and cleartext device with its file system, and locked, never
// taken as locked because no loop has its file's name (R3-6).
TEST_F(LockStepsTest, AContainerWhoseFileWasRenamedIsLockedByItsLoopAndDevice) {
    make_folder("moved");
    ASSERT_EQ(::rename(container_.file.c_str(), at("moved/0f3a7c1e.madder").c_str()), 0);
    auto unknown = container_; // as the login check gives it
    unknown.device = unknown.inode = 0;
    fake_->set_property(container_.loop, "Loop", "SetupByUID", g_variant_new_uint32(0));
    for (const bool told : {false, true}) {
        if (told) {
            fake_->set_property(container_.loop, "Loop", "BackingFile",
                                g_variant_new_bytestring(at("moved/0f3a7c1e.madder").c_str()));
        }
        for (const auto& container : {container_, unknown}) {
            const auto now = vermilion::find_drive_now(*client_, container);
            ASSERT_TRUE(now.is_ok());
            EXPECT_EQ(now.value().loop, container_.loop);
            EXPECT_EQ(now.value().cleartext, container_.cleartext);
        }
    }
    const auto now = vermilion::find_drive_now(*client_, unknown);
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    EXPECT_EQ(vermilion::lock_drive(*client_, unknown, now.value()).kind,
              vermilion::LockAttempt::Kind::Locked);
    EXPECT_FALSE(fake_->has(container_.cleartext));
}

TEST_F(LockStepsTest, LocksNoLoopThatNoLongerHoldsTheContainersFile) {
    const auto now = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(now.is_ok());
    auto replaced = container_;
    replaced.inode += 1; // the loop holds another container now: this one was locked meanwhile
    replaced.fs_uuid = kOtherUuid;
    const auto attempt = vermilion::lock_drive(*client_, replaced, now.value());
    EXPECT_EQ(attempt.kind, vermilion::LockAttempt::Kind::Locked);
    EXPECT_EQ(calls_on(container_.loop), Strings{});
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    EXPECT_EQ(vermilion::lock_drive(*client_, container_, now.value()).kind,
              vermilion::LockAttempt::Kind::Locked);
    EXPECT_EQ(calls_on(container_.loop), (Strings{"Encrypted.Lock", "Loop.Delete"}));
}

// The loop goes by itself at the Lock, and another opening takes its number at once: that loop is
// not detached.
TEST_F(LockStepsTest, DetachesNoLoopThatAnotherOpeningHasTaken) {
    fake_udisks::Script script;
    script.reuse_numbers = true;
    fake_->set_script(script);
    const auto now = vermilion::find_drive_now(*client_, container_);
    ASSERT_TRUE(now.is_ok());
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    std::string taken;
    const auto number = [&, reads = 0](const vermilion::UdisksClient& udisks,
                                       const std::string& object) mutable {
        if (++reads == 2) { // after the Lock
            taken = client_->loop_setup(fd_).value();
        }
        return tools_->tools().opening_number(udisks, object);
    };
    EXPECT_EQ(vermilion::lock_drive(*client_, container_, now.value(), number).kind,
              vermilion::LockAttempt::Kind::Locked);
    EXPECT_EQ(taken, container_.loop);
    EXPECT_EQ(calls_on(container_.loop), Strings{"Encrypted.Lock"});
    EXPECT_TRUE(fake_->has(taken));
}

TEST_F(LockStepsTest, EndsInRoundsAndScansAgainAfterEach) {
    const auto user = [](int n) {
        return fake_scan({fake_user(4000000 + n, "p" + std::to_string(n))});
    };
    tools_->set_scans({user(1), user(2), user(3), user(4)});
    const Holders holders =
        vermilion::end_holders(tools_->tools(), {makedev(252, 0)}, {}, nullptr, 7, 3);
    EXPECT_EQ(tools_->ended(), (std::vector<std::vector<pid_t>>{{4000001}, {4000002}, {4000003}}));
    EXPECT_EQ(tools_->graces(), (std::vector<int>{7, 7, 7}));
    EXPECT_EQ(tools_->scanned().size(), 4u);
    EXPECT_EQ(holders.left, Strings{"p4"}); // the last scan's, not ended
    EXPECT_EQ(holders.ended.size(), 3u);
}

TEST_F(LockStepsTest, StopsWhenAScanFindsNoneToEnd) {
    vermilion::SessionCore core;
    core.user_manager = 4000009;
    tools_->set_scans(
        {fake_scan({fake_user(4000001, "vim"), fake_user(4000009, "user-manager"),
                    fake_user(4000008, "Xwayland")},
                   2, 5),
         fake_scan({fake_user(4000009, "user-manager"), fake_user(4000002, "ide")}, 1, 4)});
    const auto ide = ide_process(4000002, -1, true);
    const Holders holders =
        vermilion::end_holders(tools_->tools(), {makedev(252, 0)}, core, ide.get(), 7, 3);
    EXPECT_EQ(tools_->ended(), (std::vector<std::vector<pid_t>>{{4000001}}));
    EXPECT_EQ(tools_->scanned().size(), 2u);
    EXPECT_EQ(holders.core, Strings{"user-manager"});
    EXPECT_EQ(holders.left, Strings{"ide"}); // spared: it answered, it is never ended
    EXPECT_EQ(holders.others, 1);
    EXPECT_EQ(holders.hidden, 4);
    EXPECT_TRUE(holders.looked);
    tools_->set_scan_fails(true);
    EXPECT_FALSE(vermilion::end_holders(tools_->tools(), {}, core, nullptr, 7, 3).looked);
}

// The start of a lock scans again after the endings, but at sleep the unmount comes first: its time
// does not hold two scans (S3d-1).
TEST_F(LockStepsTest, ScansOnceBeforeTheUnmountAtSleep) {
    for (const auto reason : {vermilion::LockReason::Sleep, vermilion::LockReason::Idle}) {
        const bool sleeps = reason == vermilion::LockReason::Sleep;
        tools_->set_scans({fake_scan({fake_user(4000001, "make")}), fake_scan({})});
        const std::size_t before = tools_->scanned().size();
        const auto start = vermilion::start_lock(request(reason), *client_, tools_->tools(), 3);
        EXPECT_EQ(tools_->scanned().size() - before, sleeps ? 1u : 2u);
        EXPECT_EQ(start.holders.complete, !sleeps);
        EXPECT_EQ(start.holders.ended.size(), 1u);
        ASSERT_TRUE(client_->mount(container_.cleartext).is_ok());
    }
}

// An IDE that a scan sees is spared until it may_be_ended(): one that left has its time to let go
// of the drive, and only then it is ended as any program (R4-11).
TEST_F(LockStepsTest, SparesAnIdeThatLeftForAsLongAsItHas) {
    tools_->set_scans({fake_scan({fake_user(4000002, "ide")})});
    for (const int left_ms : {60000, 0}) {
        vermilion::IdeProcess ide(4000002, -1, left_ms);
        ide.left();
        const Holders holders =
            vermilion::end_holders(tools_->tools(), {makedev(252, 0)}, {}, &ide, 7, 1);
        EXPECT_EQ(holders.left, Strings{"ide"});
        EXPECT_EQ(tools_->ended().size(), left_ms == 0 ? 1u : 0u);
    }
}

TEST(LockToolsTest, TheRealToolsLookAtThisSystemWithoutEndingAnything) {
    const vermilion::LockTools tools = vermilion::real_lock_tools(::getuid());
    const auto table = tools.read_mounts();
    ASSERT_TRUE(table) << table.error().message;
    EXPECT_TRUE(vermilion::mount_at(table.value(), "/").has_value());
    const auto users = tools.find_users({makedev(4095, 1048575)}, false); // a device nothing is on
    ASSERT_TRUE(users) << users.error().message;
    EXPECT_TRUE(users.value().users.empty());
}

TEST(LockWordsTest, SaysWhatTheLockWaitsFor) {
    Holders holders;
    holders.core = {"gnome-shell", "Xwayland", "systemd", "dbus-daemon"};
    holders.left = {"vim\xff"};
    holders.others = 1;
    const std::vector<vermilion::InnerMount> inner = {{}};
    EXPECT_EQ(vermilion::held_by(holders, inner),
              vermilion::kHeldByCore | vermilion::kHeldByStubborn | vermilion::kHeldByOtherAccount |
                  vermilion::kHeldByInnerMount);
    EXPECT_EQ(vermilion::held_by(Holders{}, {}), 0u);
    Holders blind;
    blind.looked = false;
    EXPECT_EQ(vermilion::held_by(blind, {}), vermilion::kHeldUnseen);
    Holders cut;
    cut.complete = false;
    EXPECT_EQ(vermilion::held_by(cut, {}), vermilion::kStillLooking);
    const std::string start = "The encrypted project is not locked yet. ";
    const std::string end =
        " Nothing new can reach its files, and it locks as soon as that lets go.";
    const std::pair<unsigned, std::string> cases[] = {
        {vermilion::kHeldByCore | vermilion::kHeldByStubborn,
         "Part of your desktop session (gnome-shell, Xwayland, systemd, ...) is still using it."},
        {vermilion::kHeldByStubborn,
         "A program that did not quit (vim\xef\xbf\xbd) is still using it."},
        {vermilion::kHeldByOtherAccount, "A program of another account is still using it."},
        {vermilion::kHeldByInnerMount, "Something mounted inside it could not be unmounted."},
        {vermilion::kHeldUnseen, "A program Vermilion cannot see is still using it."},
        {vermilion::kStillLooking | vermilion::kHeldUnseen,
         "Vermilion is still looking for the program that uses it."},
    };
    for (const auto& [causes, words] : cases) {
        const std::string message = vermilion::pending_message(causes, holders);
        EXPECT_EQ(message, start + words + end);
        EXPECT_TRUE(vermilion::is_guard_text(message));
    }
}

} // namespace
