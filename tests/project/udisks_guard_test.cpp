// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the udisks calls only the guard makes, against the fake udisks on a private bus: the
// forced unmount's option, a loop's owner, the person's loops with their files, and the file
// system mounted at a place.

#include <fcntl.h>
#include <gio/gio.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fake_udisks.h"
#include "project/udisks_client.h"
#include "project_test_util.h"

namespace {

using fake_udisks::FakeUdisks;
using fake_udisks::kBlocks;
using fake_udisks::kPassphrase;
using vermilion::UdisksClient;
using vermilion::UdisksFailure;
using vermilion::UdisksLoop;

const std::string kNoAsk = "{'auth.no_user_interaction': <true>";

class UdisksGuardTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        fake_ = std::make_unique<FakeUdisks>();
        GDBusConnection* bus = fake_->connect();
        ASSERT_NE(bus, nullptr);
        client_.emplace(bus);
        g_object_unref(bus);
    }

    void TearDown() override {
        client_.reset();
        fake_.reset();
        FolderTest::TearDown();
    }

    // A loop of `backing`, unlocked and mounted at `point`: its cleartext object.
    std::string mounted(const std::string& backing, const std::string& point) {
        const std::string loop = fake_->add_loop(fake_udisks::bytes_of(backing));
        fake_udisks::Script script;
        script.mount_point = point;
        fake_->set_script(script);
        const auto clear = client_->unlock(loop, kPassphrase);
        EXPECT_TRUE(clear.is_ok());
        EXPECT_TRUE(client_->mount(clear.value()).is_ok());
        return clear.value();
    }

    std::unique_ptr<FakeUdisks> fake_;
    std::optional<UdisksClient> client_;
};

TEST_F(UdisksGuardTest, UnmountsByForceWithUdisksForceOption) {
    const std::string clear = mounted(at("a.madder"), at("mount"));
    ASSERT_TRUE(client_->force_unmount(clear).is_ok());
    const auto calls = fake_->calls();
    ASSERT_FALSE(calls.empty());
    EXPECT_EQ(calls.back().object, clear);
    EXPECT_EQ(calls.back().method, "Filesystem.Unmount");
    EXPECT_EQ(calls.back().arguments, "(" + kNoAsk + ", 'force': <true>},)");
    EXPECT_TRUE(calls.back().no_interaction);
    EXPECT_TRUE(client_->mount_points(clear).value().empty());
}

TEST_F(UdisksGuardTest, AForcedUnmountReportsUdisksRefusal) {
    const std::string clear = mounted(at("a.madder"), at("mount"));
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorizedCanObtain",
                     "Not authorized");
    const auto forced = client_->force_unmount(clear);
    ASSERT_FALSE(forced.is_ok());
    EXPECT_EQ(forced.error().failure, UdisksFailure::NotAuthorized);
}

TEST_F(UdisksGuardTest, ListsTheLoopsOfOnePersonWithTheirFiles) {
    const std::string mine = fake_->add_loop(fake_udisks::bytes_of(at("a.madder")));
    const std::string theirs = fake_->add_loop(fake_udisks::bytes_of(at("b.madder")));
    fake_->set_property(theirs, "Loop", "SetupByUID", g_variant_new_uint32(4242));
    const std::string gone = fake_->add_loop(fake_udisks::bytes_of(at("c.madder")));
    fake_->detach(gone);
    fake_->add_loop(at("d.madder")); // no NUL at its end: not one path
    auto loops = client_->loops_of_user(::getuid());
    ASSERT_TRUE(loops.is_ok());
    std::vector<std::string> seen;
    for (const UdisksLoop& loop : loops.value()) {
        seen.push_back(loop.object + " " + loop.backing_file);
    }
    EXPECT_EQ(seen, (std::vector<std::string>{mine + " " + at("a.madder"), gone + " "}));
    loops = client_->loops_of_user(4242);
    ASSERT_TRUE(loops.is_ok());
    ASSERT_EQ(loops.value().size(), 1u);
    EXPECT_EQ(loops.value()[0].backing_file, at("b.madder"));
    fake_->drop_name();
    EXPECT_EQ(client_->loops_of_user(::getuid()).error().failure, UdisksFailure::NoUdisks);
}

TEST_F(UdisksGuardTest, SaysWhetherItListsAnObject) {
    const std::string loop = fake_->add_loop(fake_udisks::bytes_of("/home/u/a.madder"));
    EXPECT_TRUE(client_->lists(loop).value());
    ASSERT_TRUE(client_->delete_loop(loop).is_ok());
    EXPECT_FALSE(client_->lists(loop).value());
    EXPECT_FALSE(client_->lists("/org/freedesktop/UDisks2/block_devices/loop9").value());
}

TEST_F(UdisksGuardTest, FindsTheFileSystemMountedAtAPlace) {
    const std::string clear = mounted(at("a.madder"), at("mount"));
    EXPECT_EQ(client_->filesystem_mounted_at(at("mount")).value(), clear);
    EXPECT_EQ(client_->filesystem_mounted_at(at("mount/inner")).value(), std::nullopt);
    EXPECT_EQ(client_->filesystem_mounted_at(at("moun")).value(), std::nullopt);
    ASSERT_TRUE(client_->unmount(clear).is_ok());
    EXPECT_EQ(client_->filesystem_mounted_at(at("mount")).value(), std::nullopt);
}

} // namespace
