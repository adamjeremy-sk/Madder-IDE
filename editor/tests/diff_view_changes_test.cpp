// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of moving through the changes of the diff view on a real display (the tests skip without
// one): the current change, its band, the status line, the wrap notice and the scroll to it.

#include "ui/diff_view.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "core/diff_job.h"
#include "core/diff_messages.h"
#include "core/diff_rows.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_resource.h"
#include "ui/diff_pane.h"
#include "ui/diff_text_view.h"

namespace {

using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using diff_pixels::spin;
using diff_pixels::spin_until;
using vermilion::change_status;
using vermilion::DiffReport;
using vermilion::ReportKind;
using vermilion::ui::diff_text_view_paint;
using vermilion::ui::DiffPane;
using vermilion::ui::DiffView;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffViewChangesTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-changes-XXXXXX", nullptr);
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

// Line `n` of the texts below: long enough to scroll a pane sideways.
std::string long_line(const std::string& start, int n) {
    return start + " " + std::to_string(n) + " " + std::string(120, 'x') + "\n";
}

// 120 long lines against the same lines with line 40 changed, lines 70 and 71 removed and a line
// added after line 100: three changes, far apart, each beyond the first screen of a pane.
DiffReport three_changes() {
    std::string left;
    std::string right;
    for (int n = 0; n < 120; ++n) {
        left += long_line("line", n);
        if (n == 40) {
            right += long_line("changed", n);
        } else if (n != 70 && n != 71) {
            right += long_line("line", n);
        }
        if (n == 100) {
            right += long_line("added", n);
        }
    }
    return report_of(left, right);
}

// A report that says why the sides cannot be compared.
DiffReport problem_report() {
    DiffReport report;
    report.kind = ReportKind::Problem;
    report.message = vermilion::missing_message(vermilion::kDiskName);
    return report;
}

// Shows `report` and runs the main loop until both panes have their text.
void show_all(DiffView& view, const DiffReport& report) {
    bool done = false;
    view.show(report, [&done] { done = true; });
    run_until(done);
    EXPECT_TRUE(done);
}

// The band that `pane` paints, as "begin-end".
std::string band_of(DiffPane& pane) {
    const vermilion::ui::DiffPaint* paint = diff_text_view_paint(pane.view());
    if (paint == nullptr) {
        return "(no paint)";
    }
    return std::to_string(paint->band_begin) + "-" + std::to_string(paint->band_end);
}

// The rows of change `index` of `report`, as "begin-end".
std::string rows_of(const DiffReport& report, std::size_t index) {
    const vermilion::DiffChange& change = report.layout.changes[index];
    return std::to_string(change.row_begin) + "-" + std::to_string(change.row_end);
}

std::size_t first_row(const DiffReport& report, std::size_t index) {
    return report.layout.changes[index].row_begin;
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

// Scrolls both panes of `view` sideways, away from the line start.
void scroll_sideways(DiffView& view) {
    for (DiffPane* pane : {&view.left(), &view.right()}) {
        gtk_adjustment_set_value(across_of(*pane), 200.0);
        EXPECT_FALSE(at_line_start(*pane));
    }
}

TEST_F(DiffViewChangesTest, TheFirstChangeIsCurrentOnceBothPanesHaveTheirText) {
    const DiffReport report = three_changes();
    ASSERT_EQ(report.layout.changes.size(), 3U);
    DiffView view;
    bool done = false;
    std::size_t count_in_done = 0;
    view.show(report, [&] {
        done = true;
        count_in_done = view.change_count();
    });
    EXPECT_EQ(view.change_count(), 0U);
    view.next_change(); // nothing to move through while the panes fill
    EXPECT_EQ(view.message(), report.message);
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(count_in_done, 3U);
    EXPECT_EQ(view.change_count(), 3U);
    EXPECT_EQ(view.current_change(), 0U);
    EXPECT_EQ(view.message(), change_status(report, 0));
    EXPECT_EQ(band_of(view.left()), rows_of(report, 0));
    EXPECT_EQ(band_of(view.right()), rows_of(report, 0));
    // The scroll to it waits until GTK has laid out the text.
    EXPECT_TRUE(view.left().scrolling());
    EXPECT_TRUE(view.right().scrolling());
}

TEST_F(DiffViewChangesTest, NextAndPreviousMoveThroughTheChangesAndWrapAround) {
    const DiffReport report = three_changes();
    DiffView view;
    show_all(view, report);
    view.next_change();
    EXPECT_EQ(view.current_change(), 1U);
    EXPECT_EQ(view.message(), change_status(report, 1));
    EXPECT_EQ(band_of(view.left()), rows_of(report, 1));
    EXPECT_EQ(band_of(view.right()), rows_of(report, 1));
    view.next_change();
    EXPECT_EQ(view.current_change(), 2U);
    EXPECT_EQ(view.message(), change_status(report, 2));
    EXPECT_EQ(band_of(view.right()), rows_of(report, 2));
    view.next_change();
    EXPECT_EQ(view.current_change(), 0U);
    EXPECT_EQ(view.message(), change_status(report, 0) + ". Wrapped to the top");
    EXPECT_EQ(view.message(),
              "Change 1 of 3: line 41 in the editor, line 41 in the editor. Wrapped to the top");
    EXPECT_EQ(band_of(view.left()), rows_of(report, 0));
    view.previous_change();
    EXPECT_EQ(view.current_change(), 2U);
    EXPECT_EQ(view.message(), change_status(report, 2) + ". Wrapped to the bottom");
    EXPECT_EQ(band_of(view.left()), rows_of(report, 2));
    view.previous_change();
    EXPECT_EQ(view.current_change(), 1U);
    EXPECT_EQ(view.message(), change_status(report, 1));
    EXPECT_EQ(band_of(view.right()), rows_of(report, 1));
}

TEST_F(DiffViewChangesTest, OneChangeWrapsToItself) {
    const DiffReport report = report_of("a\n", "b\n");
    DiffView view;
    show_all(view, report);
    ASSERT_EQ(view.change_count(), 1U);
    view.next_change();
    EXPECT_EQ(view.current_change(), 0U);
    EXPECT_EQ(view.message(), change_status(report, 0) + ". Wrapped to the top");
    view.previous_change();
    EXPECT_EQ(view.message(), change_status(report, 0) + ". Wrapped to the bottom");
    EXPECT_EQ(band_of(view.left()), "0-1");
}

TEST_F(DiffViewChangesTest, TheLastChangeKeepsTheNewlineNote) {
    const DiffReport report =
        report_of("a\nb\nc\nd\ne\nf\ng\nh\ni\nj", "a\nB\nc\nd\ne\nf\ng\nh\ni\nj\n");
    ASSERT_FALSE(report.newline_note.empty());
    DiffView view;
    show_all(view, report);
    ASSERT_EQ(view.change_count(), 2U);
    view.previous_change();
    EXPECT_EQ(view.current_change(), 1U);
    EXPECT_EQ(view.message(), change_status(report, 1) + ". Wrapped to the bottom");
    EXPECT_NE(view.message().find(". No newline at the end of the text in the editor. Wrapped"),
              std::string::npos);
}

TEST_F(DiffViewChangesTest, IdenticalTextsAProblemAndAMessageHaveNothingToMoveThrough) {
    DiffView view;
    view.next_change();
    view.previous_change();
    EXPECT_EQ(view.message(), "");
    show_all(view, report_of("same\n", "same\n"));
    EXPECT_EQ(view.change_count(), 0U);
    view.next_change();
    EXPECT_EQ(view.message(), "The two texts are identical.");
    EXPECT_EQ(band_of(view.left()), "0-0");
    EXPECT_FALSE(view.left().scrolling());
    show_all(view, problem_report());
    EXPECT_EQ(view.change_count(), 0U);
    view.previous_change();
    EXPECT_EQ(view.message(), "Cannot compare: the file on disk is missing.");
    show_all(view, three_changes());
    view.next_change();
    ASSERT_EQ(view.current_change(), 1U);
    view.show_message("Comparing...");
    EXPECT_EQ(view.change_count(), 0U);
    EXPECT_EQ(view.current_change(), 0U);
    EXPECT_EQ(band_of(view.left()), "0-0");
    EXPECT_EQ(band_of(view.right()), "0-0");
    EXPECT_FALSE(view.left().scrolling());
    EXPECT_FALSE(view.right().scrolling());
    view.next_change();
    EXPECT_EQ(view.message(), "Comparing...");
}

TEST_F(DiffViewChangesTest, ANewReportForgetsTheChangesAtOnceAndStartsAtItsFirst) {
    const DiffReport first = three_changes();
    DiffView view;
    show_all(view, first);
    view.next_change();
    view.next_change();
    // A cancelled report changes nothing.
    view.show(DiffReport{}, {});
    EXPECT_EQ(view.change_count(), 3U);
    EXPECT_EQ(view.current_change(), 2U);
    const DiffReport second = report_of("one\ntwo\nthree\n", "one\n2\nthree\n");
    bool done = false;
    view.show(second, [&done] { done = true; });
    EXPECT_EQ(view.change_count(), 0U);
    EXPECT_EQ(view.current_change(), 0U);
    view.previous_change();
    EXPECT_EQ(view.message(), second.message);
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(view.change_count(), 1U);
    EXPECT_EQ(view.current_change(), 0U);
    EXPECT_EQ(band_of(view.left()), rows_of(second, 0));
    EXPECT_EQ(view.message(), change_status(second, 0));
}

TEST_F(DiffViewChangesTest, TheListenerHearsEachChangeOfTheCount) {
    DiffView view;
    std::vector<std::size_t> heard;
    view.set_changes_listener([&] { heard.push_back(view.change_count()); });
    show_all(view, three_changes());
    EXPECT_EQ(heard, (std::vector<std::size_t>{3}));
    view.next_change();
    view.show(DiffReport{}, {});
    show_all(view, report_of("a\n", "b\n"));
    EXPECT_EQ(heard, (std::vector<std::size_t>{3, 0, 1}));
    view.show_message("Comparing...");
    view.show_message("Comparing again...");
    show_all(view, report_of("same\n", "same\n"));
    show_all(view, problem_report());
    EXPECT_EQ(heard, (std::vector<std::size_t>{3, 0, 1, 0}));
    // A listener set later replaces the first; an empty one is allowed.
    int later = 0;
    view.set_changes_listener([&later] { ++later; });
    show_all(view, three_changes());
    EXPECT_EQ(later, 1);
    EXPECT_EQ(heard.size(), 4U);
    view.set_changes_listener({});
    view.show_message("Comparing...");
    EXPECT_EQ(later, 1);
}

TEST_F(DiffViewChangesTest, TheCurrentChangeIsScrolledAQuarterDownAtTheLineStart) {
    const DiffReport report = three_changes();
    DiffView view;
    Shown shown(view.widget());
    show_all(view, report);
    DiffPane& left = view.left();
    DiffPane& right = view.right();
    EXPECT_TRUE(spin_until([&] {
        return at_quarter(left, first_row(report, 0)) && at_quarter(right, first_row(report, 0));
    }));
    ASSERT_TRUE(spin_until([&] { return !left.scrolling() && !right.scrolling(); }));
    spin(300); // the end of GTK's scroll animation
    scroll_sideways(view);
    view.next_change();
    EXPECT_TRUE(spin_until([&] {
        return at_quarter(left, first_row(report, 1)) && at_quarter(right, first_row(report, 1)) &&
               at_line_start(left) && at_line_start(right);
    }));
    spin(300);
    // Back up the text.
    scroll_sideways(view);
    view.previous_change();
    EXPECT_TRUE(spin_until([&] {
        return at_quarter(left, first_row(report, 0)) && at_quarter(right, first_row(report, 0)) &&
               at_line_start(left) && at_line_start(right);
    }));
}

} // namespace
