// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the login check against the fake udisks: the person's unlocked containers found (not
// locked ones, not other files, not another account's) without looking at their files, those the
// registered IDEs have open told apart by what udisks shows, the traces of the listed encrypted
// projects cleaned for both of udisks' mount folders and their numbered names, and a cleaning that
// does not end, which never holds the check.

#include "apps/vermilion-guard/login_sweep.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/trace_prefixes.h"
#include "core/settings_file.h"
#include "lock_fixture.h"
#include "project/container_name.h"
#include "test_loop.h"
#include "test_png.h"

namespace {

using vermilion::GuardContainer;
using vermilion::KnownProject;
using Strings = std::vector<std::string>;

const std::string kListedUuid = "1a2b3c4d-5b2d-4e8f-9a6c-1d2e3f405162";

KnownProject listed(const std::string& uuid, int n) {
    return {"/c/" + uuid.substr(0, 8) + ".madder",
            "",
            std::string(31, '0') + std::to_string(n),
            uuid,
            "2026-12-16",
            std::string(63, 'd') + std::to_string(n)};
}

class LoginSweepTest : public guard_test::LockTest {
protected:
    // A loop of `backing` (as the kernel names it), unlocked when `unlocked`: its object.
    std::string loop_of(const std::string& backing, bool unlocked) {
        const std::string loop = fake_->add_loop(fake_udisks::bytes_of(backing));
        if (unlocked) {
            EXPECT_TRUE(client_->unlock(loop, fake_udisks::kPassphrase).is_ok());
        }
        return loop;
    }

    // Writes the IDE's list in the test's state folder.
    void write_list(const std::vector<KnownProject>& projects) {
        vermilion::ProjectList list;
        for (const KnownProject& project : projects) {
            ASSERT_TRUE(list.put_first(project));
        }
        make_folder("state/vermilion");
        vermilion::SettingsFile state(at("state/vermilion/state.ini"));
        state.load();
        vermilion::store_projects(list, state, "ide");
        ASSERT_TRUE(state.save());
    }
};

TEST_F(LoginSweepTest, FindsThePersonsUnlockedContainers) {
    loop_of(at("1a2b3c4d.madder"), false);
    loop_of(at("disk.img"), true);
    const std::string theirs = loop_of(at("2b3c4d5e.madder"), true);
    fake_->set_property(theirs, "Loop", "SetupByUID", g_variant_new_uint32(::getuid() + 1));
    const std::string deleted = loop_of(at("3c4d5e6f.madder") + " (deleted)", true);
    const auto found = vermilion::find_unlocked_containers(*client_, ::getuid());
    ASSERT_TRUE(found.is_ok());
    ASSERT_EQ(found.value().size(), 2u);
    const GuardContainer& open = found.value()[0];
    EXPECT_EQ(open.file, container_.file);
    EXPECT_EQ(open.device, 0u); // the file is never looked at
    EXPECT_EQ(open.inode, 0u);
    EXPECT_EQ(open.loop, container_.loop);
    EXPECT_EQ(open.cleartext, container_.cleartext);
    EXPECT_EQ(open.filesystem, container_.cleartext);
    EXPECT_EQ(open.mount, mount_);
    EXPECT_EQ(open.digits, "0f3a7c1e");
    EXPECT_EQ(open.fs_uuid, guard_test::kFsUuid);
    const GuardContainer& gone = found.value()[1];
    EXPECT_EQ(gone.file, at("3c4d5e6f.madder"));
    EXPECT_EQ(gone.device, 0u);
    EXPECT_EQ(gone.inode, 0u);
    EXPECT_EQ(gone.loop, deleted);
    EXPECT_EQ(gone.mount, "");
    EXPECT_EQ(gone.digits, "3c4d5e6f");
}

// A container whose file was renamed while it was open, and udisks started again since: it is found
// by its UUIDs, its digits from the LUKS UUID, also when udisks shows it as root's, if it is
// mounted where udisks mounts this user's drives. Another image is no container of Vermilion's,
// whatever UUIDs it has (S3a-4).
TEST_F(LoginSweepTest, FindsAContainerWhoseFileWasRenamedByItsUuids) {
    fake_udisks::Script script;
    script.mount_point = "/run/media/" + std::string(g_get_user_name()) + "/1a2b3c4d";
    fake_->set_script(script);
    const std::string renamed = loop_of(at("My project.madder"), true);
    const std::string clear = *client_->cleartext_of(renamed).value();
    const auto find = [&](uid_t uid) {
        std::vector<GuardContainer> others;
        const auto found = vermilion::find_unlocked_containers(*client_, uid);
        EXPECT_TRUE(found.is_ok());
        for (const GuardContainer& each : found.value()) {
            if (each.loop == renamed) {
                others.push_back(each);
            }
        }
        return others;
    };
    fake_->set_property(renamed, "Block", "IdUUID", g_variant_new_string(kListedUuid.c_str()));
    EXPECT_TRUE(find(::getuid()).empty()); // its file system is not one Vermilion made
    const std::string own = vermilion::container_fs_uuid(kListedUuid);
    fake_->set_property(clear, "Block", "IdUUID", g_variant_new_string(own.c_str()));
    ASSERT_EQ(find(::getuid()).size(), 1u);
    EXPECT_EQ(find(::getuid())[0].digits, "1a2b3c4d");
    EXPECT_EQ(find(::getuid())[0].file, at("My project.madder"));
    EXPECT_EQ(find(::getuid())[0].fs_uuid, own);
    fake_->set_property(renamed, "Loop", "SetupByUID", g_variant_new_uint32(0));
    EXPECT_TRUE(find(4242).empty()); // root's, not mounted: perhaps another person's
    ASSERT_TRUE(client_->mount(clear).is_ok());
    EXPECT_EQ(find(4242).size(), 1u);
    fake_->set_property(renamed, "Loop", "SetupByUID", g_variant_new_uint32(4243));
    EXPECT_TRUE(find(4242).empty()); // another person's
}

// A loop of root's for each snap costs the find no read of udisks' objects of its own (R5-3).
TEST_F(LoginSweepTest, ReadsUdisksObjectsNoOftenerWithManySnaps) {
    GDBusConnection* bus = fake_->connect();
    std::atomic<int> reads{0};
    g_dbus_connection_add_filter(
        bus,
        [](GDBusConnection*, GDBusMessage* message, gboolean incoming, gpointer count) {
            const char* member = g_dbus_message_get_member(message);
            if (!incoming && g_strcmp0(member, "GetManagedObjects") == 0) {
                ++*static_cast<std::atomic<int>*>(count);
            }
            return message;
        },
        &reads, nullptr);
    {
        const vermilion::UdisksClient udisks(bus);
        ASSERT_TRUE(vermilion::find_unlocked_containers(udisks, 4242).is_ok());
        const int without = reads.exchange(0);
        for (int i = 0; i < 20; ++i) {
            const std::string snap = fake_->add_loop(
                fake_udisks::bytes_of("/var/lib/snapd/snaps/a_" + std::to_string(i) + ".snap"));
            fake_->set_property(snap, "Loop", "SetupByUID", g_variant_new_uint32(0));
        }
        ASSERT_TRUE(vermilion::find_unlocked_containers(udisks, 4242).is_ok());
        EXPECT_EQ(reads, without);
    }
    g_dbus_connection_close_sync(bus, nullptr, nullptr); // no filter runs after this
    g_object_unref(bus);
}

// A container is the one an IDE has open when udisks shows the same loop, cleartext device, digits
// and file system: its file's name and its device and inode play no part (R2-2).
TEST_F(LoginSweepTest, TellsTheContainersOpenInAnIdeByWhatUdisksShows) {
    GuardContainer found = container_;
    found.file = "/home/u/link/0f3a7c1e.madder"; // the kernel's name, links resolved
    found.device = found.inode = 0;
    EXPECT_TRUE(vermilion::is_claimed(found, {container_}));
    EXPECT_FALSE(vermilion::is_claimed(found, {}));
    // The loop's number taken by another container since: never claimed by the loop alone.
    const std::vector<std::pair<std::string GuardContainer::*, std::string>> others = {
        {&GuardContainer::loop, "/org/freedesktop/UDisks2/block_devices/loop7"},
        {&GuardContainer::cleartext, "/org/freedesktop/UDisks2/block_devices/dm_2d3"},
        {&GuardContainer::digits, "1a2b3c4d"},
        {&GuardContainer::fs_uuid, "1a2b3c4d-5b2d-4c8e-9a1f-3d6b8e2c4a70"}};
    for (const auto& [field, value] : others) {
        GuardContainer open = container_;
        open.*field = value;
        EXPECT_FALSE(vermilion::is_claimed(found, {open})) << value;
    }
}

TEST_F(LoginSweepTest, CleansTheListedProjectsTracesForBothMountFolders) {
    write_list({listed(kListedUuid, 1),
                listed(guard_test::kFsUuid, 2),
                {"/p/1", "Plain", std::string(31, '0') + "3"}});
    const std::string user = "someone";
    const auto projects = vermilion::listed_encrypted_projects(at("state"));
    ASSERT_EQ(projects.size(), 2u);
    const vermilion::TraceWork work =
        vermilion::listed_trace_work(folders(), user, projects, {"0f3a7c1e"});
    EXPECT_EQ(work.prefixes,
              (Strings{"file:///media/someone/1a2b3c4d/", "file:///run/media/someone/1a2b3c4d/"}));
    EXPECT_EQ(work.fs_uuids, Strings{vermilion::container_fs_uuid(kListedUuid)});
    EXPECT_TRUE(vermilion::listed_encrypted_projects(at("nothing")).empty());
}

TEST_F(LoginSweepTest, HandsOnTheUnclaimedContainersThenCleansTheListedTraces) {
    write_list({listed(kListedUuid, 1)});
    const std::string user = g_get_user_name();
    const std::string numbered = "file:///media/" + user + "/1a2b3c4d12/a.txt";
    make_file("cache/thumbnails/normal/a.png", guard_test::thumbnail_of(numbered));
    make_file("cache/thumbnails/normal/b.png",
              guard_test::thumbnail_of("file:///media/" + user + "/1a2b3c4dx/b.txt"));
    make_file("data/gvfs-metadata/uuid-" + vermilion::container_fs_uuid(kListedUuid), "notes");
    make_file("data/gvfs-metadata/uuid-" + kListedUuid, "not of the file system");
    const std::string unclaimed = loop_of(at("3c4d5e6f.madder") + " (deleted)", true);
    vermilion::LoginSweep sweep(client_->with_timeout(client_->timeout_ms()), nullptr, ::getuid(),
                                user, tools_->tools());
    std::vector<GuardContainer> found;
    std::string error = "none told";
    bool done = false;
    vermilion::LoginSweepReport report;
    sweep.start(
        {folders()}, {}, [&](const GuardContainer& each) { return each.loop == container_.loop; },
        [&](const vermilion::LoginSweepReport& sofar) {
            found = sofar.unclaimed;
            error = sofar.error;
        },
        [&](const vermilion::LoginSweepReport& traces) {
            report = traces;
            done = true;
        });
    ASSERT_TRUE(guard_test::iterate_until([&] { return done; }, 10000));
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].loop, unclaimed);
    EXPECT_EQ(error, "");
    EXPECT_EQ(report.traces_removed, 2);
    EXPECT_FALSE(exists("cache/thumbnails/normal/a.png"));
    EXPECT_TRUE(exists("cache/thumbnails/normal/b.png"));
    EXPECT_FALSE(exists("data/gvfs-metadata/uuid-" + vermilion::container_fs_uuid(kListedUuid)));
    EXPECT_TRUE(exists("data/gvfs-metadata/uuid-" + kListedUuid));
}

TEST_F(LoginSweepTest, ReportsThatUdisksCouldNotBeAsked) {
    fake_->drop_name();
    vermilion::LoginSweep sweep(client_->with_timeout(client_->timeout_ms()), nullptr, ::getuid(),
                                "u", tools_->tools());
    bool done = false;
    std::string error;
    sweep.start(
        {}, {}, [](const GuardContainer&) { return false; },
        [&](const vermilion::LoginSweepReport& sofar) {
            error = sofar.error;
            done = true;
        },
        [](const vermilion::LoginSweepReport&) {});
    ASSERT_TRUE(guard_test::iterate_until([&] { return done; }, 10000));
    EXPECT_EQ(error, vermilion::kNoUdisksReason);
}

// A cleaning that never ends (a thumbnail of a file on a mount that does not answer) is a job of
// its own: the check hands on what it found and ends all the same (R2-2).
TEST_F(LoginSweepTest, TheCheckEndsWhileItsCleaningHangs) {
    tools_->hold_cleanings();
    auto sweep = std::make_unique<vermilion::LoginSweep>(
        client_->with_timeout(client_->timeout_ms()), nullptr, ::getuid(), "u", tools_->tools());
    std::vector<GuardContainer> found;
    bool ended = false;
    const auto cleaned = std::make_shared<bool>(false); // told after the test, when released
    sweep->start(
        {folders()}, {}, [](const GuardContainer&) { return false; },
        [&](const vermilion::LoginSweepReport& sofar) {
            found = sofar.unclaimed;
            ended = true;
            sweep.reset(); // the service gives the check up at its end
        },
        [cleaned](const vermilion::LoginSweepReport&) { *cleaned = true; });
    ASSERT_TRUE(guard_test::iterate_until([&] { return ended; }, 10000));
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].loop, container_.loop);
    EXPECT_TRUE(guard_test::iterate_until([this] { return tools_->cleanings() == 1; }, 5000));
    EXPECT_FALSE(*cleaned);
}

} // namespace
