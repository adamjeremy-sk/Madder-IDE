// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of StartReport on a real display (the tests skip without one): the window's first frame,
// the idle moment after it and the manual ready, each written once, with the clock's age.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ui/gtkx/signal.h"
#include "ui/manual_library.h"
#include "ui/start_report.h"

namespace {

using vermilion::ui::ManualLibrary;
using vermilion::ui::StartReport;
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

class StartReportTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_display = gtk_init_check();
        // A GLib or GTK critical (a source removed twice, for one) ends the test program, so the
        // test fails.
        g_log_set_always_fatal(G_LOG_LEVEL_CRITICAL);
    }

    // The window is made here, after the display check, and shown by the tests that need it.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        gtk_window_set_default_size(window_, 300, 200);
    }

    void TearDown() override {
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    // A report on `window` (the test's window when none is named) and the manual, whose lines go
    // to lines_, whose clock gives 10, 20, 30 and so on, one step a call, and whose call after the
    // idle line adds "warm-ups" to lines_.
    std::unique_ptr<StartReport> report(GtkWindow* window = nullptr) {
        return std::make_unique<StartReport>(
            window != nullptr ? window : window_, manual_,
            [this](const std::string& line) { lines_.push_back(line); },
            [this]() -> std::optional<std::int64_t> {
                age_ += 10;
                return age_;
            },
            [this] { lines_.push_back("warm-ups"); });
    }

    GtkWindow* window_ = nullptr;
    ManualLibrary manual_;
    Lines lines_;
    std::int64_t age_ = 0;
};

TEST_F(StartReportTest, TheFirstFrameAndTheIdleMomentAfterItAreWrittenOnce) {
    gtk_window_present(window_);
    std::unique_ptr<StartReport> started = report();
    pump_until([this] { return lines_.size() >= 3; });
    EXPECT_EQ(lines_, (Lines{"Start: first frame at 10 ms", "Start: idle at 20 ms", "warm-ups"}));
    int frames = 0;
    vermilion::gtkx::SignalConnection counted = vermilion::gtkx::connect<void(GdkFrameClock*)>(
        gtk_widget_get_frame_clock(GTK_WIDGET(window_)), "after-paint",
        [&frames](GdkFrameClock*) { ++frames; });
    for (int i = 0; i < 3; ++i) {
        gtk_widget_queue_draw(GTK_WIDGET(window_));
        pump_until([&frames, i] { return frames > i; });
        pump_for(50);
    }
    EXPECT_GE(frames, 3); // later frames came, and wrote nothing
    EXPECT_EQ(lines_.size(), 3u);
}

TEST_F(StartReportTest, AWindowThatIsNotRealizedYetIsWatchedFromItsRealize) {
    std::unique_ptr<StartReport> started = report();
    pump_for(200);
    EXPECT_TRUE(lines_.empty()); // no frame yet, so no idle line either
    gtk_window_present(window_);
    pump_until([this] { return lines_.size() >= 3; });
    pump_for(100);
    EXPECT_EQ(lines_, (Lines{"Start: first frame at 10 ms", "Start: idle at 20 ms", "warm-ups"}));
}

TEST_F(StartReportTest, TheIdleMomentComesAfterARedrawAndBeforeTheWarmUps) {
    gtk_window_present(window_);
    // When the first frame is written: work at the priority of a redraw that waits (it comes
    // first) and work at the warm-ups' priority, G_PRIORITY_LOW (it comes after the idle moment
    // and the call after it).
    const auto marker = [](gpointer data) {
        Lines* lines = static_cast<Lines*>(data);
        lines->push_back(lines->size() == 1 ? "redraw" : "warm-up");
        return G_SOURCE_REMOVE;
    };
    StartReport started(
        window_, manual_,
        [this, marker](const std::string& line) {
            lines_.push_back(line);
            if (lines_.size() == 1) {
                g_idle_add_full(G_PRIORITY_LOW, marker, &lines_, nullptr);
                g_idle_add_full(GDK_PRIORITY_REDRAW, marker, &lines_, nullptr);
            }
        },
        [] { return std::optional<std::int64_t>(5); }, [this] { lines_.push_back("after idle"); });
    pump_until([this] { return lines_.size() >= 5; });
    EXPECT_EQ(lines_, (Lines{"Start: first frame at 5 ms", "redraw", "Start: idle at 5 ms",
                             "after idle", "warm-up"}));
}

TEST_F(StartReportTest, TheManualReadyLineComesWhenItIsReadOnce) {
    std::unique_ptr<StartReport> started = report();
    pump_for(50);
    EXPECT_TRUE(lines_.empty());
    manual_.load_now();
    EXPECT_EQ(lines_, (Lines{"Start: manual ready at 10 ms"}));
    manual_.load_now();
    pump_for(100);
    EXPECT_EQ(lines_, (Lines{"Start: manual ready at 10 ms"}));
}

TEST_F(StartReportTest, TheWarmUpsHandBackWritesTheManualLine) {
    std::unique_ptr<StartReport> started = report();
    manual_.prepare();
    pump_until([this] { return manual_.ready() && !lines_.empty(); });
    EXPECT_EQ(lines_, (Lines{"Start: manual ready at 10 ms"}));
}

TEST_F(StartReportTest, AManualThatIsReadyAlreadyGivesNoLine) {
    manual_.load_now();
    std::unique_ptr<StartReport> started = report();
    gtk_window_present(window_);
    pump_until([this] { return lines_.size() >= 3; });
    pump_for(100);
    EXPECT_EQ(lines_, (Lines{"Start: first frame at 10 ms", "Start: idle at 20 ms", "warm-ups"}));
}

TEST_F(StartReportTest, WithoutAnAgeTheLinesSayAnUnknownTime) {
    gtk_window_present(window_);
    StartReport started(
        window_, manual_, [this](const std::string& line) { lines_.push_back(line); },
        [] { return std::optional<std::int64_t>(); }, {}); // no call after the idle line
    pump_until([this] { return lines_.size() >= 2; });
    manual_.load_now();
    EXPECT_EQ(lines_,
              (Lines{"Start: first frame at an unknown time", "Start: idle at an unknown time",
                     "Start: manual ready at an unknown time"}));
}

TEST_F(StartReportTest, WarmUpsStartedAfterTheIdleLineReadTheManual) {
    // As the program does it: the manual's warm-up is asked for after the idle line.
    gtk_window_present(window_);
    StartReport started(
        window_, manual_, [this](const std::string& line) { lines_.push_back(line); },
        [] { return std::optional<std::int64_t>(7); }, [this] { manual_.prepare_when_idle(); });
    pump_until([this] { return lines_.size() >= 3; });
    EXPECT_EQ(lines_, (Lines{"Start: first frame at 7 ms", "Start: idle at 7 ms",
                             "Start: manual ready at 7 ms"}));
}

TEST_F(StartReportTest, AReportDestroyedBeforeTheFrameWritesNothing) {
    gtk_window_present(window_);
    std::unique_ptr<StartReport> started = report();
    started.reset();
    pump_for(200);
    manual_.load_now();
    pump_for(50);
    EXPECT_TRUE(lines_.empty());
}

TEST_F(StartReportTest, AReportDestroyedBetweenTheFrameAndTheIdleMomentWritesNoMore) {
    gtk_window_present(window_);
    std::unique_ptr<StartReport> started = report();
    // One frame is one turn of the main loop: the idle moment that it asks for comes later.
    pump_until([this] { return !lines_.empty(); });
    ASSERT_EQ(lines_, (Lines{"Start: first frame at 10 ms"}));
    started.reset();
    // A report made at once on a window that never paints takes the same memory (the allocator
    // reuses it), so an idle moment that the destroyed report left waiting would write through it.
    GtkWindow* other = GTK_WINDOW(gtk_window_new()); // toplevel, never shown; destroyed below
    std::unique_ptr<StartReport> next = report(other);
    pump_for(200);
    EXPECT_EQ(lines_, (Lines{"Start: first frame at 10 ms"}));
    next.reset();
    gtk_window_destroy(other);
}

TEST_F(StartReportTest, AWindowDestroyedBeforeItPaintsGivesNoFrameLine) {
    gtk_window_present(window_); // realized now; it paints on a later turn of the main loop
    std::unique_ptr<StartReport> started = report();
    gtk_window_destroy(window_);
    window_ = nullptr;
    pump_for(200);
    EXPECT_TRUE(lines_.empty());
    manual_.load_now();
    EXPECT_EQ(lines_, (Lines{"Start: manual ready at 10 ms"}));
}

} // namespace
