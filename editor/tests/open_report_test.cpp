// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of OpenReport on a real display (the tests skip without one): the check's line at once,
// the load's line at the window's next frame, with the clock's time of that frame.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/open_timing.h"
#include "ui/open_report.h"

namespace {

using vermilion::LoadTimes;
using vermilion::ui::OpenReport;
using Lines = std::vector<std::string>;

bool g_display = false;

// Runs the main loop until `done` is true, for at most ten seconds.
void pump_until(const std::function<bool()>& done) {
    const gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// Runs the main loop for `milliseconds`.
void pump_for(int milliseconds) {
    const gint64 deadline = g_get_monotonic_time() + milliseconds * 1000;
    while (g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

LoadTimes times(std::int64_t started_us, std::int64_t read_us, std::int64_t language_us) {
    LoadTimes result;
    result.started_us = started_us;
    result.read_us = read_us;
    result.language_us = language_us;
    return result;
}

class OpenReportTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_display = gtk_init_check();
        // A GLib or GTK critical ends the test program, so the test fails.
        g_log_set_always_fatal(G_LOG_LEVEL_CRITICAL);
    }

    // The window is made here, after the display check; report_ watches it.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        gtk_window_set_default_size(window_, 300, 200);
        report_ = std::make_unique<OpenReport>(
            window_, [this](const std::string& line) { lines_.push_back(line); },
            [this] { return now_us_; });
    }

    void TearDown() override {
        report_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    // Shows the window and waits until its first frames are painted and nothing is left to draw.
    void show() {
        gtk_window_present(window_);
        pump_for(300);
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<OpenReport> report_;
    Lines lines_;
    std::int64_t now_us_ = 0; // what the report's clock gives
};

TEST_F(OpenReportTest, TheCheckIsWrittenAtOnce) {
    report_->checked("main.cpp", 3400);
    EXPECT_EQ(lines_, (Lines{"Open: main.cpp checked in 3 ms"}));
    report_->checked("big.log", 1234567);
    EXPECT_EQ(lines_,
              (Lines{"Open: main.cpp checked in 3 ms", "Open: big.log checked in 1234 ms"}));
}

TEST_F(OpenReportTest, TheLoadIsWrittenAtTheNextFrameWithItsTime) {
    show();
    now_us_ = 1000000;
    report_->opened("main.cpp", "C++", times(1000000, 12400, 31999));
    EXPECT_TRUE(lines_.empty()); // not before the frame
    now_us_ = 1052999;           // the frame comes later: its time is the clock's then
    pump_until([this] { return !lines_.empty(); });
    EXPECT_EQ(lines_,
              (Lines{"Open: main.cpp (C++) read in 12 ms, language in 31 ms, shown at 52 ms"}));
}

TEST_F(OpenReportTest, TheReportAsksForTheFrameItself) {
    show();
    int frames = 0;
    vermilion::gtkx::SignalConnection counted = vermilion::gtkx::connect<void(GdkFrameClock*)>(
        gtk_widget_get_frame_clock(GTK_WIDGET(window_)), "after-paint",
        [&frames](GdkFrameClock*) { ++frames; });
    // Waits until 200 ms pass without a frame (for at most ten seconds): a window just shown may
    // still paint, more so while other tests run. From then on nothing on the screen changes.
    const gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    gint64 quiet_since = g_get_monotonic_time();
    int seen = frames;
    while (g_get_monotonic_time() - quiet_since < 200 * 1000 && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
        if (frames != seen) {
            seen = frames;
            quiet_since = g_get_monotonic_time();
        }
    }
    ASSERT_GE(g_get_monotonic_time() - quiet_since, 200 * 1000) << "the window never went quiet";
    now_us_ = 3000;
    report_->opened("notes.txt", "Plain Text", times(1000, 800, 20));
    pump_until([this] { return !lines_.empty(); });
    EXPECT_EQ(
        lines_,
        (Lines{"Open: notes.txt (Plain Text) read in 0 ms, language in 0 ms, shown at 2 ms"}));
    EXPECT_GT(frames, seen); // the frame that the report asked for
}

TEST_F(OpenReportTest, LoadsThatEndBeforeAFrameShareItInTheirOrder) {
    show();
    report_->opened("a.py", "Python 3", times(1000000, 1000, 2000));
    report_->opened("b.md", "Markdown", times(1500000, 3000, 4000));
    report_->opened("c.txt", "Plain Text", times(1900000, 5000, 0));
    now_us_ = 2000000;
    pump_until([this] { return lines_.size() >= 3; });
    pump_for(100);
    EXPECT_EQ(lines_,
              (Lines{"Open: a.py (Python 3) read in 1 ms, language in 2 ms, shown at 1000 ms",
                     "Open: b.md (Markdown) read in 3 ms, language in 4 ms, shown at 500 ms",
                     "Open: c.txt (Plain Text) read in 5 ms, language in 0 ms, shown at 100 ms"}));
}

TEST_F(OpenReportTest, ALoadAfterAFrameWaitsForTheNextOne) {
    show();
    now_us_ = 2000000;
    report_->opened("a.py", "Python 3", times(1000000, 1000, 2000));
    pump_until([this] { return lines_.size() == 1; });
    pump_for(100);
    ASSERT_EQ(lines_.size(), 1u);
    report_->opened("b.md", "Markdown", times(4000000, 3000, 4000));
    EXPECT_EQ(lines_.size(), 1u);
    now_us_ = 4250000;
    pump_until([this] { return lines_.size() == 2; });
    pump_for(100);
    EXPECT_EQ(lines_,
              (Lines{"Open: a.py (Python 3) read in 1 ms, language in 2 ms, shown at 1000 ms",
                     "Open: b.md (Markdown) read in 3 ms, language in 4 ms, shown at 250 ms"}));
}

TEST_F(OpenReportTest, AWindowThatIsNotRealizedGetsTheLineAtOnce) {
    now_us_ = 1010000;
    report_->opened("a.c", "C", times(1000000, 4000, 5000));
    EXPECT_EQ(lines_, (Lines{"Open: a.c (C) read in 4 ms, language in 5 ms, shown at 10 ms"}));
    pump_for(100);
    EXPECT_EQ(lines_.size(), 1u);
}

TEST_F(OpenReportTest, AReportDestroyedBeforeTheFrameWritesNothing) {
    show();
    report_->opened("a.py", "Python 3", times(1000000, 1000, 2000));
    report_.reset();
    gtk_widget_queue_draw(GTK_WIDGET(window_));
    pump_for(300);
    EXPECT_TRUE(lines_.empty());
}

} // namespace
