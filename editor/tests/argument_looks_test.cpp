// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the looks at a launch's arguments: every answer in its place, one share that is silent,
// and many names at once (LB-31). No display is needed.

#include "ui/argument_looks.h"

#include <glib.h>
#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/open_arguments.h"
#include "core/open_queue.h"

namespace {

using vermilion::ArgumentFile;
using vermilion::PathKind;
using vermilion::PathLook;
using vermilion::ui::ArgumentLooks;
using Strings = std::vector<std::string>;

// Runs the main loop until `done` is true, for at most ten seconds.
bool pump_until(const std::function<bool()>& done) {
    const gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

// "/dead..." answers once `alive` is true; "/dir..." is a folder; everything else is a file.
struct Disk {
    std::atomic<bool> alive{false};
    std::atomic<int> running{0};
    std::atomic<int> most{0};

    PathLook look(const std::string& path) {
        const int now = ++running;
        int seen = most;
        while (now > seen && !most.compare_exchange_weak(seen, now)) {
        }
        while (path.rfind("/dead", 0) == 0 && !alive) {
            g_usleep(1000);
        }
        --running;
        PathLook look;
        look.kind = path.rfind("/dir", 0) == 0 ? PathKind::Directory : PathKind::File;
        return look;
    }
};

class ArgumentLooksTest : public ::testing::Test {
protected:
    void look_at(const std::vector<ArgumentFile>& arguments, unsigned silent_ms) {
        looks_ = std::make_unique<ArgumentLooks>(
            arguments, silent_ms,
            ArgumentLooks::Callbacks{[this] { ++done_; }, [this] { ++silent_; }},
            [disk = disk_](const std::string& path) { return disk->look(path); });
        looks_->start();
    }

    void TearDown() override { disk_->alive = true; }

    std::shared_ptr<Disk> disk_ = std::make_shared<Disk>();
    std::unique_ptr<ArgumentLooks> looks_;
    int done_ = 0;
    int silent_ = 0;
};

TEST_F(ArgumentLooksTest, EachAnswerIsInItsPlace) {
    look_at({{"a", "/a"}, {"web", std::nullopt}, {"dir", "/dir"}}, 5000);
    EXPECT_EQ(done_, 0) << "never inside start()";
    ASSERT_TRUE(pump_until([this] { return done_ == 1; }));
    ASSERT_EQ(looks_->looks().size(), 3u);
    EXPECT_EQ(looks_->looks()[0]->kind, PathKind::File);
    EXPECT_FALSE(looks_->looks()[1].has_value());
    EXPECT_EQ(looks_->looks()[2]->kind, PathKind::Directory);
    EXPECT_EQ(looks_->waiting(), Strings{});
    EXPECT_EQ(silent_, 0);
}

TEST_F(ArgumentLooksTest, WithoutAPathItIsDoneFromTheMainLoop) {
    look_at({{"web", std::nullopt}}, 5000);
    EXPECT_EQ(done_, 0);
    EXPECT_TRUE(pump_until([this] { return done_ == 1; }));
}

TEST_F(ArgumentLooksTest, ASilentShareIsToldOnceAndNamed) {
    look_at({{"a", "/a"}, {"dead", "/dead/b"}}, 50);
    ASSERT_TRUE(pump_until([this] { return silent_ == 1; }));
    EXPECT_EQ(done_, 0);
    EXPECT_EQ(looks_->waiting(), Strings{"/dead/b"});
    EXPECT_TRUE(looks_->looks()[0].has_value());
    disk_->alive = true;
    ASSERT_TRUE(pump_until([this] { return done_ == 1; }));
    EXPECT_EQ(silent_, 1);
    EXPECT_TRUE(looks_->looks()[1].has_value());
}

TEST_F(ArgumentLooksTest, SilenceMayEndIt) {
    look_at({{"dead", "/dead/b"}}, 1);
    ASSERT_TRUE(pump_until([this] { return silent_ == 1; }));
    looks_.reset();
    disk_->alive = true;
    const gint64 end = g_get_monotonic_time() + 50 * 1000;
    pump_until([end] { return g_get_monotonic_time() >= end; });
    EXPECT_EQ(done_, 0);
}

TEST_F(ArgumentLooksTest, ThousandsOfNamesTakeAFewThreadsAtATime) {
    std::vector<ArgumentFile> arguments;
    for (int i = 0; i < 2000; ++i) {
        const std::string name = "/f" + std::to_string(i);
        arguments.push_back({name, name});
    }
    look_at(arguments, 5000);
    ASSERT_TRUE(pump_until([this] { return done_ == 1; }));
    EXPECT_LE(disk_->most, static_cast<int>(vermilion::OpenQueue::kLooksAtOnce));
    EXPECT_EQ(looks_->waiting(), Strings{});
}

} // namespace
