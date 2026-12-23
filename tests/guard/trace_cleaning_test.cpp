// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of one cleaning of the traces in a temporary home, with gvfs's metadata daemon on a fake
// user manager (fake_systemd): stopped and waited for before its files go, left alone when there
// is nothing of gvfs to delete, a recently used files list that cannot be read told, and two
// cleanings at once.

#include "apps/vermilion-guard/trace_cleaning.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "apps/vermilion-guard/gvfs_metadata_clean.h"
#include "apps/vermilion-guard/trace_prefixes.h"
#include "fake_systemd.h"
#include "project/systemd_user.h"
#include "test_png.h"
#include "trace_fixture.h"

namespace {

using vermilion::TraceReport;
using vermilion::TraceWork;
using Clock = std::chrono::steady_clock;

const std::string kUuid = "0f3a7c1e-5b2d-4c8e-9a1f-3d6b8e2c4a70";
const std::string kPrefix = "file:///run/media/u/0f3a7c1e/";

// A recently used files list GLib refuses to read: one file named twice.
std::string twice(const std::string& uri) {
    const std::string item = "<bookmark href=\"" + uri +
                             "\" added=\"2026-12-20T10:00:00Z\" modified=\"2026-12-20T10:00:00Z\" "
                             "visited=\"2026-12-20T10:00:00Z\"/>\n";
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\">\n" + item + item +
           "</xbel>\n";
}

long long ms_since(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

class TraceCleaningTest : public guard_test::TraceTest {
protected:
    void SetUp() override {
        TraceTest::SetUp();
        fake_ = std::make_unique<fake_systemd::FakeSystemd>(std::vector<std::string>{}, ::getuid());
        GDBusConnection* bus = fake_->connect_user();
        ASSERT_NE(bus, nullptr);
        systemd_ = std::make_unique<vermilion::SystemdUser>(bus, 2000);
        g_object_unref(bus);
        make_file("cache/thumbnails/normal/a.png", guard_test::thumbnail_of(kPrefix + "a.txt"));
        make_file("data/gvfs-metadata/uuid-" + kUuid, "notes");
        make_file("data/gvfs-metadata/home", "the home's notes");
    }

    void TearDown() override {
        systemd_.reset();
        fake_.reset();
        TraceTest::TearDown();
    }

    TraceWork work() const {
        return {{at("cache"), at("data"), at("state"), at("run"), at("home")}, {kPrefix}, {kUuid}};
    }

    // The user manager's calls but GetUnit, which asking a unit's state takes.
    std::vector<std::string> methods() const {
        std::vector<std::string> seen;
        for (const fake_systemd::Call& call : fake_->calls()) {
            if (call.method != "GetUnit") {
                seen.push_back(call.method + " " + call.arguments);
            }
        }
        return seen;
    }

    std::unique_ptr<fake_systemd::FakeSystemd> fake_;
    std::unique_ptr<vermilion::SystemdUser> systemd_;
};

TEST_F(TraceCleaningTest, StopsGvfsMetadataBeforeDeletingItsFiles) {
    fake_->set_active_state(vermilion::kGvfsMetadataUnit, "active");
    const TraceReport report = vermilion::clean_traces(work(), systemd_.get(), 300);
    EXPECT_EQ(methods(), std::vector<std::string>{"StopUnit ('gvfs-metadata.service', 'replace')"});
    EXPECT_EQ(fake_->active_state(vermilion::kGvfsMetadataUnit), "inactive");
    EXPECT_EQ(report.removed, 2);
    EXPECT_EQ(report.message, "");
    EXPECT_FALSE(exists("cache/thumbnails/normal/a.png"));
    EXPECT_FALSE(exists("data/gvfs-metadata/uuid-" + kUuid));
    EXPECT_TRUE(exists("data/gvfs-metadata/home"));
}

TEST_F(TraceCleaningTest, CleansTheFlatpakProgramsThumbnailsToo) {
    make_file("home/.var/app/org.kde.gwenview/cache/thumbnails/normal/b.png",
              guard_test::thumbnail_of(kPrefix + "b.txt"));
    EXPECT_EQ(vermilion::clean_traces(work(), nullptr, 300).removed, 3);
    EXPECT_FALSE(exists("home/.var/app/org.kde.gwenview/cache/thumbnails/normal/b.png"));
}

TEST_F(TraceCleaningTest, WaitsForTheDaemonToStopAtMostItsTime) {
    fake_->set_active_state(vermilion::kGvfsMetadataUnit, "deactivating");
    std::thread stops([this] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        fake_->set_active_state(vermilion::kGvfsMetadataUnit, "inactive");
    });
    Clock::time_point start = Clock::now();
    vermilion::clean_traces(work(), systemd_.get(), 2000);
    stops.join();
    EXPECT_GE(ms_since(start), 250);
    EXPECT_LT(ms_since(start), 1500);
    EXPECT_TRUE(methods().empty()); // it was stopping already
    make_file("data/gvfs-metadata/uuid-" + kUuid, "notes");
    fake_->set_active_state(vermilion::kGvfsMetadataUnit, "deactivating");
    start = Clock::now();
    const TraceReport report = vermilion::clean_traces(work(), systemd_.get(), 300);
    EXPECT_GE(ms_since(start), 250);
    EXPECT_EQ(report.removed, 1); // deleted all the same
}

TEST_F(TraceCleaningTest, LeavesTheDaemonAloneWithNothingOfGvfsToDelete) {
    fake_->set_active_state(vermilion::kGvfsMetadataUnit, "active");
    TraceWork thumbnails = work();
    thumbnails.fs_uuids.clear();
    EXPECT_EQ(vermilion::clean_traces(thumbnails, systemd_.get(), 300).removed, 1);
    EXPECT_TRUE(methods().empty());
    EXPECT_TRUE(exists("data/gvfs-metadata/uuid-" + kUuid));
    EXPECT_EQ(vermilion::clean_traces(work(), nullptr, 300).removed, 1); // no user manager
    EXPECT_FALSE(exists("data/gvfs-metadata/uuid-" + kUuid));
}

// At sleep every container's lock cleans at about the same time: each reads the list, removes
// its own drive's items and writes it back, so without one cleaning at a time the last writer puts
// back what another removed (review 1f's probe: 40 of 40 trials).
TEST_F(TraceCleaningTest, CleaningsAtOnceAllRemoveTheirItems) {
    constexpr int kDrives = 6;
    std::vector<std::string> prefixes;
    std::string items;
    for (int drive = 0; drive < kDrives; ++drive) {
        prefixes.push_back("file:///run/media/u/0f3a7c1" + std::string(1, char('a' + drive)) + "/");
    }
    for (int i = 0; i < 400; ++i) {
        for (const std::string& prefix : prefixes) {
            items += "<bookmark href=\"" + prefix + "f" + std::to_string(i) +
                     ".txt\" added=\"2026-12-20T10:00:00Z\" modified=\"2026-12-20T10:00:00Z\" "
                     "visited=\"2026-12-20T10:00:00Z\"/>\n";
        }
    }
    for (int trial = 0; trial < 10; ++trial) {
        make_file("data/recently-used.xbel",
                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\">\n" + items +
                      "</xbel>\n");
        std::atomic<int> ready{0};
        std::vector<std::thread> threads;
        for (const std::string& prefix : prefixes) {
            TraceWork one = work();
            one.fs_uuids.clear();
            one.prefixes = {prefix};
            threads.emplace_back([one, &ready] {
                ++ready;
                while (ready.load() < kDrives) {
                } // all start together
                vermilion::clean_traces(one, nullptr, 300);
            });
        }
        for (std::thread& each : threads) {
            each.join();
        }
        const std::optional<std::string> left = bytes_of("data/recently-used.xbel");
        ASSERT_TRUE(left.has_value());
        EXPECT_EQ(left->find("/run/media/u/"), std::string::npos) << "trial " << trial;
    }
}

// Only the list is cleaned one cleaning at a time: a cleaning held elsewhere (here waiting for
// gvfs's daemon to stop; a thumbnail on a mount that does not answer would hold it for good) holds
// no other (R2-2).
TEST_F(TraceCleaningTest, ACleaningThatWaitsHoldsNoOther) {
    fake_->set_active_state(vermilion::kGvfsMetadataUnit, "deactivating"); // it never stops
    std::thread waits([this] { vermilion::clean_traces(work(), systemd_.get(), 2000); });
    while (fake_->calls().empty()) { // it has asked the daemon's state: it waits
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    TraceWork thumbnails = work();
    thumbnails.fs_uuids.clear();
    const Clock::time_point start = Clock::now();
    EXPECT_EQ(vermilion::clean_traces(thumbnails, systemd_.get(), 2000).removed, 1);
    EXPECT_LT(ms_since(start), 1000);
    waits.join();
}

TEST_F(TraceCleaningTest, TellsWhenTheRecentlyUsedFilesCannotBeCleaned) {
    make_file("data/recently-used.xbel", twice(kPrefix + "a.txt"));
    const TraceReport report = vermilion::clean_traces(work(), systemd_.get(), 300);
    EXPECT_EQ(report.message, vermilion::kRecentNotCleanedMessage);
    EXPECT_EQ(report.removed, 2); // the rest went on
}

TEST_F(TraceCleaningTest, TakesTheFoldersTheIdeRegisteredWith) {
    vermilion::GuardIde ide;
    ide.cache_dir = "/c";
    ide.data_dir = "/d";
    ide.state_dir = "/s";
    ide.config_dir = "/k";
    const vermilion::TraceFolders folders =
        vermilion::ide_trace_folders(ide, {"/gc", "/gd", "/gs", "/run/u", "/home/u"});
    EXPECT_EQ(folders.cache_dir, "/c");
    EXPECT_EQ(folders.data_dir, "/d");
    EXPECT_EQ(folders.state_dir, "/s");
    EXPECT_EQ(folders.runtime_dir, "/run/u");
    EXPECT_EQ(folders.home_dir, "/home/u");
    const vermilion::TraceFolders own = vermilion::own_trace_folders();
    EXPECT_EQ(own.cache_dir, std::string(g_get_user_cache_dir()));
    EXPECT_EQ(own.data_dir, std::string(g_get_user_data_dir()));
    EXPECT_EQ(own.state_dir, std::string(g_get_user_state_dir()));
}

} // namespace
