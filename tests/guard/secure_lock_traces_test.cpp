// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the secure lock's cleanings and of the mounts inside its drive, against the fake udisks
// with fake finders and enders: the drive's traces cleaned twice, a recently used files list that
// cannot be cleaned told to the IDE, FUSE mounts inside the drive undone deepest first before its
// unmount, and a lock that waits for a mount it cannot undo.

#include <gtest/gtest.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

#include "apps/madder-guard/secure_lock.h"
#include "lock_fixture.h"
#include "test_loop.h"
#include "test_png.h"

namespace {

using madder::SecureLockReport;
using madder::SecureLockStage;
using vermilion::MountEntry;
using Strings = std::vector<std::string>;

const std::string kBusy = "org.freedesktop.UDisks2.Error.DeviceBusy";

// A recently used files list as GTK writes it, one item for each of `uris`, opened by gedit.
std::string recent_list(const std::vector<std::string>& uris) {
    const std::string time = "\"2026-12-20T10:00:00Z\"";
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\" "
                       "xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\" "
                       "xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\">\n";
    for (const std::string& uri : uris) {
        text += "<bookmark href=\"" + uri + "\" added=" + time + " modified=" + time +
                " visited=" + time +
                "><info><metadata owner=\"http://freedesktop.org\"><bookmark:applications>"
                "<bookmark:application name=\"gedit\" exec=\"&apos;gedit %u&apos;\" modified=" +
                time + " count=\"1\"/></bookmark:applications></metadata></info></bookmark>\n";
    }
    return text + "</xbel>\n";
}

// A list GLib refuses to read: one file named twice.
std::string twice(const std::string& uri) {
    return recent_list({uri, uri});
}

// A mount of the table: `point`, of `type`, of the device 0:`minor`, with `super` options.
vermilion::MountEntry mount_entry(const std::string& point, const std::string& type, unsigned minor,
                                  const Strings& super = {}) {
    vermilion::MountEntry entry;
    entry.dev_minor = minor;
    entry.root = "/";
    entry.mount_point = point;
    entry.fstype = type;
    entry.super_options = super;
    return entry;
}

class SecureLockTracesTest : public guard_test::LockTest {};

TEST_F(SecureLockTracesTest, CleansTheDrivesTracesOnceLockedAndAgainLater) {
    make_file("cache/thumbnails/normal/a.png", guard_test::thumbnail_of(uri_of("a.txt")));
    make_file("cache/thumbnails/normal/b.png", guard_test::thumbnail_of("file:///home/u/b.txt"));
    make_file("data/gvfs-metadata/uuid-" + guard_test::kFsUuid, "notes");
    make_file("data/recently-used.xbel", recent_list({uri_of("a.txt"), "file:///home/u/b.txt"}));
    const auto lock = lock_of(request());
    bool written_again = false;
    const auto reports = run(*lock, [&](const SecureLockReport& report) {
        if (report.stage == SecureLockStage::Cleaned && !written_again) {
            EXPECT_FALSE(exists("cache/thumbnails/normal/a.png"));
            written_again = true; // a thumbnailer that wrote while the first cleaning ran
            make_file("cache/thumbnails/normal/c.png", guard_test::thumbnail_of(uri_of("c.txt")));
        }
        return false;
    });
    EXPECT_TRUE(written_again);
    EXPECT_EQ(std::count_if(reports.begin(), reports.end(),
                            [](const SecureLockReport& report) {
                                return report.stage == SecureLockStage::Cleaned;
                            }),
              2);
    EXPECT_FALSE(exists("cache/thumbnails/normal/c.png"));
    EXPECT_TRUE(exists("cache/thumbnails/normal/b.png"));
    EXPECT_FALSE(exists("data/gvfs-metadata/uuid-" + guard_test::kFsUuid));
    EXPECT_EQ(bytes_of("data/recently-used.xbel")->find(uri_of("a.txt")), std::string::npos);
    EXPECT_EQ(reports.back().traces_removed, 4);
    EXPECT_EQ(reports.back().message, "");
}

// A drive that shows no mount point (unmounted before, or found unmounted by the login check) is
// still cleaned where udisks mounts it: /media/USER/DIGITS and /run/media/USER/DIGITS (R1f-15).
TEST_F(SecureLockTracesTest, CleansAtUdisksMountFoldersToo) {
    const std::string uri =
        std::string("file:///run/media/") + g_get_user_name() + "/" + container_.digits + "/d.txt";
    make_file("cache/thumbnails/normal/d.png", guard_test::thumbnail_of(uri));
    const auto lock = lock_of(request());
    run(*lock);
    EXPECT_FALSE(exists("cache/thumbnails/normal/d.png"));
}

TEST_F(SecureLockTracesTest, TellsTheIdeWhenTheRecentlyUsedFilesCannotBeCleaned) {
    make_file("data/recently-used.xbel", twice(uri_of("a.txt")));
    const auto lock = lock_of(request());
    const auto reports = run(*lock);
    EXPECT_TRUE(reports.back().locked);
    EXPECT_EQ(reports.back().message, madder::kRecentNotCleanedMessage);
}

TEST_F(SecureLockTracesTest, UndoesFuseMountsInsideTheDriveDeepestFirstBeforeItsUnmount) {
    const std::string uid = "user_id=" + std::to_string(::getuid());
    tools_->set_table({mount_entry(mount_, "ext4", 0),
                       mount_entry(mount_ + "/a", "fuse.sshfs", 41, {uid}),
                       mount_entry(mount_ + "/a/b", "fuse", 42, {uid}),
                       mount_entry(mount_ + "2/x", "fuse", 43, {uid})});
    tools_->set_fuse_polite(false);
    std::vector<std::string> before_unmount;
    fake_->before_next("Filesystem.Unmount", [&] { before_unmount = tools_->fuse_calls(); });
    const auto lock = lock_of(request());
    EXPECT_TRUE(run(*lock).back().locked);
    EXPECT_EQ(before_unmount,
              (Strings{mount_ + "/a/b", mount_ + "/a/b lazy", mount_ + "/a", mount_ + "/a lazy"}));
    ASSERT_FALSE(tools_->scanned().empty());
    EXPECT_EQ(tools_->scanned().front(),
              (std::vector<dev_t>{makedev(252, 0), makedev(0, 42), makedev(0, 41)}));
}

TEST_F(SecureLockTracesTest, WaitsForAMountInsideTheDriveThatItCannotUndo) {
    tools_->set_table({mount_entry(mount_ + "/disk", "ext4", 44)});
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    const auto lock = lock_of(request());
    const auto waiting = run(*lock, [](const SecureLockReport& report) {
        return report.stage == SecureLockStage::Pending;
    });
    ASSERT_FALSE(waiting.empty());
    EXPECT_EQ(waiting.back().causes, madder::kHeldByInnerMount);
    EXPECT_NE(waiting.back().message.find("mounted inside it"), std::string::npos);
    EXPECT_EQ(calls_on(container_.cleartext),
              (Strings{"Filesystem.Unmount", "Filesystem.Unmount force"}));
    guard_test::iterate_for(200);
    EXPECT_EQ(calls_on(container_.loop), Strings{});
    tools_->set_table({});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().done; }, 5000));
    EXPECT_TRUE(lock->report().locked);
}

// Root mounted the drive at another place too: udisks undoes the person's own mount and refuses the
// other, which is no want of a session. The lock waits for it, says so, and never fails (S3b-3).
TEST_F(SecureLockTracesTest, WaitsForAnotherAccountsMountOfTheDrive) {
    const std::string roots = at("roots");
    vermilion::MountEntry bound = mount_entry(roots, "ext4", 0);
    bound.dev_major = 252;
    tools_->set_table({bound});
    for (int i = 0; i < 500; ++i) { // the first Unmount, then each look's
        fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    }
    const auto mounted = [this](const std::vector<const char*>& points) {
        fake_->set_property(
            container_.cleartext, "Filesystem", "MountPoints",
            g_variant_new_bytestring_array(points.data(), static_cast<gssize>(points.size())));
    };
    fake_->before_next("Filesystem.Unmount", [&] { mounted({roots.c_str()}); });
    const auto lock = lock_of(request());
    run(*lock, [](const SecureLockReport& report) {
        return report.stage == SecureLockStage::Pending || report.stage == SecureLockStage::Failed;
    });
    EXPECT_EQ(lock->report().stage, SecureLockStage::Pending) << lock->report().message;
    EXPECT_EQ(lock->report().causes, madder::kHeldByInnerMount);
    guard_test::iterate_for(400); // several looks
    for (const SecureLockReport& report : reports_) {
        EXPECT_NE(report.stage, SecureLockStage::Failed) << report.message;
        EXPECT_EQ(report.causes, madder::kHeldByInnerMount) << report.message;
    }
    EXPECT_LE(reports_.size(), 4u); // told, and again after each cleaning at most
    EXPECT_EQ(calls_on(container_.loop), Strings{});
    mounted({}); // root lets go
    tools_->set_table({});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().locked; }, 10000));
}

} // namespace
