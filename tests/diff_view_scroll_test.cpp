// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff view's panes scrolling together on a real display (the tests skip without
// one): both ways on both axes, rows of different heights, and a new report forgetting the place.

#include "ui/diff_view.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

#include "core/diff_job.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_resource.h"
#include "ui/diff_pane.h"

namespace {

using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using diff_pixels::spin;
using diff_pixels::spin_until;
using vermilion::DiffReport;
using vermilion::ui::DiffPane;
using vermilion::ui::DiffView;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffViewScrollTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-view-scroll-XXXXXX", nullptr);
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

// 150 lines long enough to scroll a pane sideways, against the same lines with line 20 and line 120
// changed: two changes, the second far down.
DiffReport two_changes() {
    std::string left;
    std::string right;
    for (int n = 0; n < 150; ++n) {
        const std::string tail = " " + std::to_string(n) + " " + std::string(200, 'x') + "\n";
        left += "line" + tail;
        right += (n == 20 || n == 120 ? "changed" : "line") + tail;
    }
    return report_of(left, right);
}

GtkTextView* text_of(DiffPane& pane) {
    return GTK_TEXT_VIEW(pane.view());
}
GtkAdjustment* down(DiffPane& pane) {
    return gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(pane.view()));
}
GtkAdjustment* across(DiffPane& pane) {
    return gtk_scrollable_get_hadjustment(GTK_SCROLLABLE(pane.view()));
}

// The top of `row` in `pane`, in the coordinates of its vertical value.
int top_of(DiffPane& pane, int row) {
    GtkTextIter line;
    gtk_text_buffer_get_iter_at_line(gtk_text_view_get_buffer(text_of(pane)), &line, row);
    int top = 0;
    int height = 0;
    gtk_text_view_get_line_yrange(text_of(pane), &line, &top, &height);
    return top;
}

// The row at the top of `pane`.
int top_row(DiffPane& pane) {
    GtkTextIter line;
    int top = 0;
    gtk_text_view_get_line_at_y(text_of(pane), &line,
                                static_cast<int>(gtk_adjustment_get_value(down(pane))), &top);
    return gtk_text_iter_get_line(&line);
}

// Shows `report` with every fold shown (Show All: the tests scroll over rows that are folded at
// first) and waits until both panes have their text and the scroll to the first change has ended.
void show_all(DiffView& view, const DiffReport& report) {
    bool done = false;
    view.show(report, [&done] { done = true; });
    run_until(done);
    ASSERT_TRUE(done);
    view.show_all_folds(true);
    ASSERT_TRUE(spin_until([&] { return !view.left().scrolling() && !view.right().scrolling(); }));
    spin(300); // the end of GTK's scroll animation
}

TEST_F(DiffViewScrollTest, ThePanesScrollTogetherBothWaysUpAndDownAndSideways) {
    DiffView view;
    Shown shown(view.widget());
    show_all(view, two_changes());
    DiffPane& left = view.left();
    DiffPane& right = view.right();
    gtk_adjustment_set_value(down(left), top_of(left, 80));
    EXPECT_EQ(top_row(right), 80);
    EXPECT_EQ(gtk_adjustment_get_value(down(right)), top_of(right, 80));
    gtk_adjustment_set_value(down(right), top_of(right, 30));
    EXPECT_EQ(top_row(left), 30);
    gtk_adjustment_set_value(across(left), 150.0);
    EXPECT_EQ(gtk_adjustment_get_value(across(right)), 150.0);
    gtk_adjustment_set_value(across(right), 40.0);
    EXPECT_EQ(gtk_adjustment_get_value(across(left)), 40.0);
}

TEST_F(DiffViewScrollTest, WithHigherRowsInOnePaneTheCurrentChangeIsAQuarterDownInBoth) {
    const DiffReport report = two_changes();
    ASSERT_EQ(report.layout.changes.size(), 2U);
    const int row = static_cast<int>(report.layout.changes[1].row_begin);
    DiffView view;
    Shown shown(view.widget());
    show_all(view, report);
    // Rows 30 to 99 of the left pane become 12 pixels higher, as a line of another script can be.
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(text_of(view.left()));
    GtkTextTag* higher =
        gtk_text_buffer_create_tag(buffer, nullptr, "pixels-below-lines", 12, nullptr);
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_line(buffer, &start, 30);
    gtk_text_buffer_get_iter_at_line(buffer, &end, 100);
    gtk_text_buffer_apply_tag(buffer, higher, &start, &end);
    ASSERT_TRUE(
        spin_until([&] { return top_of(view.left(), row) - top_of(view.right(), row) == 840; }));
    view.next_change();
    const auto quarter_down = [&](DiffPane& pane) {
        const int below =
            top_of(pane, row) - static_cast<int>(gtk_adjustment_get_value(down(pane)));
        const int quarter = gtk_widget_get_height(pane.view()) / 4;
        return below > quarter - 20 && below < quarter + 20;
    };
    EXPECT_TRUE(spin_until([&] {
        return !view.left().scrolling() && !view.right().scrolling() && quarter_down(view.left()) &&
               quarter_down(view.right()) && top_row(view.left()) == top_row(view.right());
    }));
}

TEST_F(DiffViewScrollTest, ANewReportOrMessageForgetsWhereThePanesWereScrolled) {
    DiffView view;
    Shown shown(view.widget());
    show_all(view, two_changes());
    DiffPane& left = view.left();
    DiffPane& right = view.right();
    gtk_adjustment_set_value(down(left), top_of(left, 80));
    gtk_adjustment_set_value(across(left), 150.0);
    // Identical texts: no change, so no scroll; the panes start at the top and the left edge.
    std::string same;
    for (int n = 0; n < 150; ++n) {
        same += "same " + std::to_string(n) + " " + std::string(200, 'x') + "\n";
    }
    view.show_message("Comparing...");
    show_all(view, report_of(same, same));
    spin(300);
    for (DiffPane* pane : {&left, &right}) {
        EXPECT_EQ(gtk_adjustment_get_value(down(*pane)), 0.0);
        EXPECT_EQ(gtk_adjustment_get_value(across(*pane)), 0.0);
    }
    gtk_adjustment_set_value(down(right), top_of(right, 80));
    gtk_adjustment_set_value(across(right), 150.0);
    show_all(view, report_of(same, same));
    spin(300);
    for (DiffPane* pane : {&left, &right}) {
        EXPECT_EQ(gtk_adjustment_get_value(down(*pane)), 0.0);
        EXPECT_EQ(gtk_adjustment_get_value(across(*pane)), 0.0);
    }
}

} // namespace
