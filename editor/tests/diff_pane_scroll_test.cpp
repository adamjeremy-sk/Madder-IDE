// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a diff pane's scroll to a row on a real display (the tests skip without one): a quarter
// of the way down at the line start, after GTK has laid out the text, and when it is cancelled.

#include "ui/diff_pane.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <system_error>

#include "core/diff_job.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_resource.h"

namespace {

using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using diff_pixels::spin;
using diff_pixels::spin_until;
using vermilion::DiffReport;
using vermilion::PaneSide;
using vermilion::ui::DiffPane;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffPaneScrollTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-scroll-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            cache_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", cache_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    static void TearDownTestSuite() {
        std::error_code error;
        std::filesystem::remove_all(cache_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }
};

// 150 lines long enough to scroll a pane sideways, against the same lines with line 60 changed and
// line 120 changed: two changes far down, and a long last row.
DiffReport two_changes() {
    std::string left;
    std::string right;
    for (int n = 0; n < 150; ++n) {
        const std::string tail = " " + std::to_string(n) + " " + std::string(120, 'x') + "\n";
        left += "line" + tail;
        right += (n == 60 || n == 120 ? "changed" : "line") + tail;
    }
    return report_of(left, right);
}

std::size_t first_row(const DiffReport& report, std::size_t index) {
    return report.layout.changes[index].row_begin;
}

// Shows the left text of `report` in `pane` with every fold open (the tests scroll to rows that are
// folded at first); `then` (may be empty) runs inside the fill's done, after the folds are opened.
void fill(DiffPane& pane, const DiffReport& report, const std::function<void()>& then = {}) {
    bool done = false;
    pane.show(report.left_text, report.layout, [&] {
        pane.show_all_folds(true);
        if (then) {
            then();
        }
        done = true;
    });
    run_until(done);
    ASSERT_TRUE(done);
}

// True when the top of `row` lies a quarter of the way down the pane, give or take a row.
bool at_quarter(DiffPane& pane, std::size_t row) {
    int top = 0;
    int height = 0;
    diff_pixels::row_place(GTK_TEXT_VIEW(pane.view()), static_cast<int>(row), top, height);
    const int quarter = gtk_widget_get_height(pane.view()) / 4;
    return height > 0 && top > quarter - height && top < quarter + height;
}

GtkAdjustment* across_of(DiffPane& pane) {
    return gtk_scrollable_get_hadjustment(GTK_SCROLLABLE(pane.view()));
}

// True when the pane shows the start of its lines: GTK scrolls a line start to the left margin.
bool at_line_start(DiffPane& pane) {
    return gtk_adjustment_get_value(across_of(pane)) <=
           gtk_text_view_get_left_margin(GTK_TEXT_VIEW(pane.view()));
}

// Waits until no scroll waits and GTK's scroll animation (about 200 ms) is over.
void settle(DiffPane& pane) {
    ASSERT_TRUE(spin_until([&pane] { return !pane.scrolling(); }));
    spin(300);
}

// Scrolls the pane sideways, away from the line start.
void scroll_sideways(DiffPane& pane) {
    gtk_adjustment_set_value(across_of(pane), 200.0);
    EXPECT_FALSE(at_line_start(pane));
}

TEST_F(DiffPaneScrollTest, AScrollRightAfterTheFillWaitsForTheLayoutAndLandsAQuarterDown) {
    const DiffReport report = two_changes();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    EXPECT_FALSE(pane.scrolling());
    fill(pane, report, [&] { pane.scroll_to_row(first_row(report, 1)); });
    EXPECT_TRUE(pane.scrolling());
    EXPECT_TRUE(spin_until([&] { return at_quarter(pane, first_row(report, 1)); }));
    settle(pane);
    EXPECT_TRUE(at_quarter(pane, first_row(report, 1)));
}

TEST_F(DiffPaneScrollTest, AScrollGoesDownOrUpToTheLineStart) {
    const DiffReport report = two_changes();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    spin(300);
    scroll_sideways(pane);
    pane.scroll_to_row(first_row(report, 1));
    EXPECT_TRUE(
        spin_until([&] { return at_quarter(pane, first_row(report, 1)) && at_line_start(pane); }));
    settle(pane);
    scroll_sideways(pane);
    pane.scroll_to_row(first_row(report, 0));
    EXPECT_TRUE(
        spin_until([&] { return at_quarter(pane, first_row(report, 0)) && at_line_start(pane); }));
}

TEST_F(DiffPaneScrollTest, ALaterScrollReplacesTheRowOfTheOneThatWaits) {
    const DiffReport report = two_changes();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    pane.scroll_to_row(first_row(report, 0));
    pane.scroll_to_row(first_row(report, 1));
    EXPECT_TRUE(pane.scrolling());
    EXPECT_TRUE(spin_until([&] { return at_quarter(pane, first_row(report, 1)); }));
    settle(pane);
    EXPECT_TRUE(at_quarter(pane, first_row(report, 1)));
}

TEST_F(DiffPaneScrollTest, ARowPastTheLastIsTheStartOfTheLastRow) {
    const DiffReport report = two_changes();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    settle(pane);
    scroll_sideways(pane);
    // The last row is long: its end lies far to the right.
    const int last = static_cast<int>(report.layout.rows.size()) - 1;
    pane.scroll_to_row(100000);
    EXPECT_TRUE(spin_until([&] {
        return diff_pixels::row_in_view(GTK_TEXT_VIEW(pane.view()), last) && at_line_start(pane);
    }));
}

TEST_F(DiffPaneScrollTest, AShowAClearOrTheEndOfThePaneCancelsTheScrollThatWaits) {
    const DiffReport report = two_changes();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    settle(pane);
    pane.scroll_to_row(first_row(report, 1));
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    EXPECT_FALSE(pane.scrolling());
    run_until(done);
    ASSERT_TRUE(done);
    spin(500);
    ASSERT_TRUE(diff_pixels::wait_drawn(pane.view()));
    EXPECT_FALSE(at_quarter(pane, first_row(report, 1)));
    pane.scroll_to_row(first_row(report, 1));
    pane.clear();
    EXPECT_FALSE(pane.scrolling());
    {
        DiffPane gone(PaneSide::Right);
        gone.scroll_to_row(3);
        EXPECT_TRUE(gone.scrolling());
    }
    spin(300); // a source left behind would call back into the pane that is gone
}

} // namespace
