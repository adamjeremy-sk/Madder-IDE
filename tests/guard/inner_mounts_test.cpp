// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the mounts inside a drive: places compared by whole folder names, the person's FUSE
// mounts, the mount table's mounts inside the drive deepest first, and what is found and undone
// through the fake udisks (a file system it mounted inside, an encrypted image kept in the drive).

#include "apps/vermilion-guard/inner_mounts.h"

#include <gtest/gtest.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "lock_fixture.h"

namespace {

using vermilion::InnerKind;
using vermilion::InnerMount;
using vermilion::MountEntry;
using Strings = std::vector<std::string>;

std::vector<MountEntry> table_of(const std::string& text) {
    const auto table = vermilion::parse_mount_table(text);
    EXPECT_TRUE(table) << table.error().message;
    return table ? table.value() : std::vector<MountEntry>();
}

TEST(InnerMountsTest, ComparesPlacesByWholeFolderNames) {
    const struct {
        const char* path;
        const char* folder;
        bool inside;
    } cases[] = {
        {"/media/u/d", "/media/u/d", true},
        {"/media/u/d/a", "/media/u/d", true},
        {"/media/u/d/a/b", "/media/u/d/", true},
        {"/media/u/d2", "/media/u/d", false},
        {"/media/u", "/media/u/d", false},
        {"/media/u/d", "", false},
        {"/x", "/", true},
        {"/media/u/dd/a", "/media/u/d", false},
    };
    for (const auto& c : cases) {
        EXPECT_EQ(vermilion::path_is_inside(c.path, c.folder), c.inside)
            << c.path << " " << c.folder;
    }
}

TEST(InnerMountsTest, KnowsThePersonsFuseMounts) {
    const std::string mine = "user_id=" + std::to_string(::getuid());
    const std::string theirs = "user_id=" + std::to_string(::getuid() + 1);
    const struct {
        const char* type;
        std::string option;
        bool own;
    } cases[] = {{"fuse", mine, true},          {"fuse.sshfs", mine, true}, {"fuseblk", mine, true},
                 {"fuse.sshfs", theirs, false}, {"fusectl", mine, false},   {"ext4", mine, false},
                 {"fuse", "rw", false}};
    for (const auto& c : cases) {
        MountEntry entry;
        entry.fstype = c.type;
        entry.super_options = {"rw", c.option};
        EXPECT_EQ(vermilion::is_own_fuse(entry, ::getuid()), c.own) << c.type << " " << c.option;
    }
}

TEST(InnerMountsTest, FindsTheMountsInsideTheDriveDeepestFirst) {
    const auto table = table_of("20 1 252:0 / /media/u/d rw - ext4 /dev/dm-0 rw\n"
                                "21 20 0:41 / /media/u/d/a rw - fuse.sshfs h:/ rw,user_id=1000\n"
                                "22 21 0:42 / /media/u/d/a/b rw - fuse f rw,user_id=1000\n"
                                "23 20 0:43 / /media/u/d/c rw - tmpfs t rw\n"
                                "24 20 0:44 / /media/u/d/c rw - tmpfs t rw\n"
                                "25 1 0:45 / /media/u/d2 rw - ext4 /dev/dm-1 rw\n"
                                "26 1 252:0 /sub /home/u/bound rw - ext4 /dev/dm-0 rw\n");
    Strings found;
    for (const MountEntry& entry :
         vermilion::mounts_inside(table, {"/media/u/d"}, makedev(252, 0))) {
        found.push_back(std::to_string(entry.mount_id));
    }
    EXPECT_EQ(found, (Strings{"22", "24", "23", "21", "26"}));
}

class InnerMountsUdisksTest : public guard_test::LockTest {
protected:
    // A loop of `backing` unlocked and mounted at `point`: {loop, cleartext}.
    std::pair<std::string, std::string> mounted(const std::string& backing,
                                                const std::string& point) {
        const std::string loop = fake_->add_loop(fake_udisks::bytes_of(backing));
        fake_udisks::Script script;
        script.mount_point = point;
        fake_->set_script(script);
        const auto clear = client_->unlock(loop, fake_udisks::kPassphrase);
        EXPECT_TRUE(clear.is_ok());
        EXPECT_TRUE(client_->mount(clear.value()).is_ok());
        mark_calls();
        return {loop, clear.value()};
    }
};

TEST_F(InnerMountsUdisksTest, FindsAndUndoesWhatIsMountedInsideTheDrive) {
    const auto [inner_loop, inner_clear] = mounted(at("elsewhere.img"), mount_ + "/udisks");
    const auto [image_loop, image_clear] = mounted(mount_ + "/images/disk.img", at("image"));
    const std::string uid = "user_id=" + std::to_string(::getuid());
    const auto table = table_of("20 1 252:0 / " + mount_ + " rw - ext4 /dev/dm-0 rw\n" +
                                "21 20 252:1 / " + mount_ + "/udisks rw - ext4 /dev/dm-1 rw\n" +
                                "22 20 0:42 / " + mount_ + "/fuse rw - fuse f rw," + uid + "\n" +
                                "23 20 0:43 / " + mount_ + "/other rw - tmpfs t rw\n");
    const auto inner =
        vermilion::find_inner_mounts(*client_, table, {mount_}, makedev(252, 0), ::getuid());
    ASSERT_TRUE(inner.is_ok());
    Strings found;
    for (const InnerMount& mount : inner.value()) {
        found.push_back(std::to_string(static_cast<int>(mount.kind)) + " " + mount.mount_point +
                        " " + mount.object);
    }
    EXPECT_EQ(found, (Strings{"3 " + mount_ + "/other ", "1 " + mount_ + "/fuse ",
                              "0 " + mount_ + "/udisks " + inner_clear,
                              "2 " + at("image") + " " + image_loop}));
    EXPECT_EQ(inner.value()[3].device, makedev(252, 2));
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    Strings fuse;
    const auto left = vermilion::undo_inner_mounts(
        *client_,
        [&](const std::string& point, bool lazy) {
            fuse.push_back(point + (lazy ? " lazy" : ""));
            return true;
        },
        inner.value());
    ASSERT_EQ(left.size(), 1u);
    EXPECT_EQ(left[0].kind, InnerKind::Foreign);
    EXPECT_EQ(fuse, Strings{mount_ + "/fuse"});
    EXPECT_EQ(calls_on(inner_clear), (Strings{"Filesystem.Unmount", "Filesystem.Unmount force"}));
    EXPECT_EQ(calls_on(image_clear), Strings{"Filesystem.Unmount"});
    // Marked to go by itself first, it went at the Lock: Delete refused, and undone all the same.
    EXPECT_EQ(calls_on(image_loop),
              (Strings{"Loop.SetAutoclear", "Encrypted.Lock", "Loop.Delete"}));
    EXPECT_EQ(client_->backing_file(image_loop).value(), "");
}

// After the drive's forced unmount udisks lets go of a loop whose file was in it, and refuses
// to detach it (Delete needs an administrator then): marked to go by itself at the first try, it
// goes at its Lock all the same.
TEST_F(InnerMountsUdisksTest, ALoopMarkedToGoByItselfGoesThoughItCanNoLongerBeDetached) {
    const std::string loop = fake_->add_loop(fake_udisks::bytes_of(mount_ + "/disk.img"));
    ASSERT_TRUE(client_->unlock(loop, fake_udisks::kPassphrase).is_ok());
    const std::vector<InnerMount> inner = {{InnerKind::Loop, "", loop, 0}};
    const auto no_fuse = [](const std::string&, bool) { return false; };
    fake_->fail_next("Encrypted.Lock", "org.freedesktop.UDisks2.Error.Failed",
                     "Error locking /dev/dm-1 (/dev/loop1): Failed to deactivate device: Device or "
                     "resource busy");
    EXPECT_EQ(vermilion::undo_inner_mounts(*client_, no_fuse, inner).size(), 1u);
    fake_->fail_next("Loop.Delete", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    EXPECT_TRUE(vermilion::undo_inner_mounts(*client_, no_fuse, inner).empty());
    EXPECT_EQ(client_->backing_file(loop).value(), "");
}

TEST_F(InnerMountsUdisksTest, ALoopThatHasGoneIsUndone) {
    const std::string detached = fake_->add_loop(fake_udisks::bytes_of(mount_ + "/a.img"));
    const std::string removed = fake_->add_loop(fake_udisks::bytes_of(mount_ + "/b.img"));
    fake_->detach(detached);                            // the kernel let it go: it holds no file
    ASSERT_TRUE(client_->delete_loop(removed).is_ok()); // udisks lists it no more
    mark_calls();
    const std::vector<InnerMount> inner = {{InnerKind::Loop, "", detached, 0},
                                           {InnerKind::Loop, "", removed, 0}};
    EXPECT_TRUE(vermilion::undo_inner_mounts(
                    *client_, [](const std::string&, bool) { return false; }, inner)
                    .empty());
    EXPECT_EQ(calls_on(detached), Strings{});
    EXPECT_EQ(calls_on(removed), Strings{});
}

TEST_F(InnerMountsUdisksTest, LeavesWhatItCannotUndo) {
    const auto [loop, clear] = mounted(mount_ + "/disk.img", at("image"));
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    const std::vector<InnerMount> inner = {{InnerKind::Loop, at("image"), loop, 0},
                                           {InnerKind::Fuse, mount_ + "/f", "", 0}};
    const auto left = vermilion::undo_inner_mounts(
        *client_, [](const std::string&, bool) { return false; }, inner);
    ASSERT_EQ(left.size(), 2u);
    EXPECT_EQ(calls_on(loop), Strings{"Loop.SetAutoclear"});
    EXPECT_TRUE(fake_->has(clear));
}

} // namespace
