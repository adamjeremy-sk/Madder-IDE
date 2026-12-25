// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff view's folds on a real display (the tests skip without one): counted once both
// panes have their text, opened in both panes by a click in either, all shown and folded again, the
// listener, the same top row in both panes, and the scroll to a change of a large folded text.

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
#include <utility>
#include <vector>

#include "core/diff_fill.h"
#include "core/diff_job.h"
#include "core/diff_messages.h"
#include "core/diff_rows.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "still_frames.h"
#include "test_resource.h"
#include "ui/diff_pane.h"

namespace {

using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using diff_pixels::row_place;
using diff_pixels::spin_until;
using vermilion::DiffReport;
using vermilion::ReportKind;
using vermilion::ui::DiffPane;
using vermilion::ui::DiffView;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffViewFoldTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-view-fold-XXXXXX", nullptr);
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

// `lines` lines, against the same lines with every line `n` changed where n % `every` is
// `every` / 2.
DiffReport changes_every(int lines, int every) {
    std::string left;
    std::string right;
    for (int n = 0; n < lines; ++n) {
        left += "line " + std::to_string(n) + "\n";
        right += (n % every == every / 2 ? "changed " : "line ") + std::to_string(n) + "\n";
    }
    return report_of(left, right);
}

// 60 lines, against the same lines with 60 long lines added after line 20: two folds, and a right
// side that fills in more slices than the left one, so its pane ends later.
DiffReport longer_right() {
    std::string left;
    std::string right;
    for (int n = 0; n < 60; ++n) {
        left += "line " + std::to_string(n) + "\n";
        right += "line " + std::to_string(n) + "\n";
        if (n == 20) {
            for (int added = 0; added < 60; ++added) {
                right += "added " + std::to_string(added) + " " + std::string(6000, 'x') + "\n";
            }
        }
    }
    return report_of(left, right);
}

// 60 lines with line 20 and line 40 changed: three folds, behind the marker rows 0, 25 and 46.
DiffReport three_folds() {
    std::string left;
    std::string right;
    for (int n = 0; n < 60; ++n) {
        left += "line " + std::to_string(n) + "\n";
        right += (n == 20 || n == 40 ? "changed " : "line ") + std::to_string(n) + "\n";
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

// Waits until both panes have stopped moving (still_frames.h).
bool still(DiffView& view) {
    const auto read = [&view] {
        still_frames::Numbers numbers =
            still_frames::numbers_of(GTK_SCROLLABLE(view.left().view()));
        for (double number : still_frames::numbers_of(GTK_SCROLLABLE(view.right().view()))) {
            numbers.push_back(number);
        }
        return numbers;
    };
    return still_frames::wait_still(view.left().view(), read);
}

// Shows `report` in a view on the screen and waits until the scroll to its first change has ended.
void show_settled(DiffView& view, const DiffReport& report) {
    show_all(view, report);
    ASSERT_TRUE(spin_until([&] { return !view.left().scrolling() && !view.right().scrolling(); }));
    ASSERT_TRUE(still(view)); // the end of GTK's scroll animation
}

// "3 folded" or "3 shown": the view's fold_count() and folds_shown().
std::string state_of(const DiffView& view) {
    return std::to_string(view.fold_count()) + (view.folds_shown() ? " shown" : " folded");
}

// The folds of `pane` that are open, as "0 2".
std::string open_in(const DiffPane& pane) {
    std::string out;
    for (std::size_t index = 0; index < pane.fold_count(); ++index) {
        if (pane.fold_open(index)) {
            out += (out.empty() ? "" : " ") + std::to_string(index);
        }
    }
    return out;
}

// The middle of `row` of `pane` in its view's widget coordinates, a little in from the left edge.
std::pair<double, double> middle_of(DiffPane& pane, std::size_t row) {
    int top = 0;
    int height = 0;
    row_place(GTK_TEXT_VIEW(pane.view()), static_cast<int>(row), top, height);
    return {20.0, top + height / 2.0};
}

GtkAdjustment* down(DiffPane& pane) {
    return gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(pane.view()));
}

// The top of `row` in `pane`, in the coordinates of its vertical value.
int top_of(DiffPane& pane, std::size_t row) {
    GtkTextIter line;
    gtk_text_buffer_get_iter_at_line(gtk_text_view_get_buffer(GTK_TEXT_VIEW(pane.view())), &line,
                                     static_cast<int>(row));
    int top = 0;
    int height = 0;
    gtk_text_view_get_line_yrange(GTK_TEXT_VIEW(pane.view()), &line, &top, &height);
    return top;
}

// The row at the top of `pane`.
std::size_t top_row(DiffPane& pane) {
    GtkTextIter line;
    int top = 0;
    gtk_text_view_get_line_at_y(GTK_TEXT_VIEW(pane.view()), &line,
                                static_cast<int>(gtk_adjustment_get_value(down(pane))), &top);
    return static_cast<std::size_t>(gtk_text_iter_get_line(&line));
}

// True when `row` is at the very top of both panes of `view`.
bool on_top(DiffView& view, std::size_t row) {
    for (DiffPane* pane : {&view.left(), &view.right()}) {
        if (top_row(*pane) != row ||
            static_cast<int>(gtk_adjustment_get_value(down(*pane))) != top_of(*pane, row)) {
            return false;
        }
    }
    return true;
}

// True when the top of `row` lies a quarter of the way down the pane, give or take a row.
bool at_quarter(DiffPane& pane, std::size_t row) {
    int top = 0;
    int height = 0;
    row_place(GTK_TEXT_VIEW(pane.view()), static_cast<int>(row), top, height);
    const int quarter = gtk_widget_get_height(pane.view()) / 4;
    return height > 0 && top > quarter - height && top < quarter + height;
}

TEST_F(DiffViewFoldTest, TheFoldsAreCountedOnceBothPanesHaveTheirText) {
    DiffView view;
    EXPECT_EQ(view.fold_count(), 0U);
    EXPECT_FALSE(view.folds_shown());
    const DiffReport report = longer_right();
    ASSERT_EQ(report.layout.folds.size(), 2U);
    ASSERT_GT(report.right_text.size(), vermilion::kDiffFillSlice);
    ASSERT_LT(report.left_text.size(), vermilion::kDiffFillSlice);
    bool done = false;
    std::size_t at_done = 0;
    view.show(report, [&] {
        at_done = view.fold_count();
        done = true;
    });
    EXPECT_EQ(view.fold_count(), 0U);
    ASSERT_TRUE(spin_until([&] { return !view.left().filling(); }));
    ASSERT_TRUE(view.right().filling());
    EXPECT_EQ(view.fold_count(), 0U); // not until both panes have their text
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(at_done, 2U);
    EXPECT_EQ(view.fold_count(), 2U);
    EXPECT_FALSE(view.folds_shown());
    EXPECT_EQ(open_in(view.left()), "");
    EXPECT_EQ(open_in(view.right()), "");
    show_all(view, report_of("same\n", "same\n"));
    EXPECT_EQ(view.fold_count(), 0U); // identical texts
    show_all(view, report_of("a\nb\n", "a\nc\n"));
    EXPECT_EQ(view.fold_count(), 0U); // a change with too few lines around it
    show_all(view, three_folds());
    EXPECT_EQ(view.fold_count(), 3U);
    show_all(view, problem_report());
    EXPECT_EQ(view.fold_count(), 0U);
    show_all(view, three_folds());
    view.show_message("Comparing...");
    EXPECT_EQ(view.fold_count(), 0U);
}

TEST_F(DiffViewFoldTest, AClickOnAMarkerInEitherPaneOpensThatFoldInBoth) {
    const DiffReport report = three_folds();
    DiffView view;
    Shown shown(view.widget());
    show_settled(view, report);
    DiffPane& left = view.left();
    DiffPane& right = view.right();
    ASSERT_TRUE(
        spin_until([&] { return middle_of(left, 46).second > middle_of(left, 25).second; }));
    int heard = 0;
    view.set_folds_listener([&heard] { ++heard; });
    auto at = middle_of(left, 25);
    EXPECT_TRUE(left.click_at(at.first, at.second));
    EXPECT_EQ(open_in(left), "1");
    EXPECT_EQ(open_in(right), "1");
    EXPECT_EQ(heard, 1);
    at = middle_of(right, 46);
    EXPECT_TRUE(right.click_at(at.first, at.second));
    EXPECT_EQ(open_in(left), "1 2");
    EXPECT_EQ(open_in(right), "1 2");
    EXPECT_EQ(heard, 2);
    EXPECT_FALSE(view.folds_shown());
    view.open_fold(0);
    EXPECT_EQ(open_in(left), "0 1 2");
    EXPECT_EQ(open_in(right), "0 1 2");
    EXPECT_EQ(heard, 3);
    view.open_fold(2); // open already: nothing
    view.open_fold(3); // no such fold: nothing
    EXPECT_EQ(heard, 3);
    EXPECT_FALSE(view.folds_shown()); // each was opened alone
}

TEST_F(DiffViewFoldTest, ShowAllAndFoldUnchangedReachBothPanes) {
    DiffView view;
    show_all(view, three_folds());
    view.open_fold(1);
    view.show_all_folds(true);
    EXPECT_TRUE(view.folds_shown());
    for (DiffPane* pane : {&view.left(), &view.right()}) {
        EXPECT_TRUE(pane->folds_shown());
        EXPECT_EQ(open_in(*pane), "0 1 2");
    }
    view.show_all_folds(false);
    EXPECT_FALSE(view.folds_shown());
    for (DiffPane* pane : {&view.left(), &view.right()}) {
        EXPECT_FALSE(pane->folds_shown());
        EXPECT_EQ(open_in(*pane), ""); // the one opened alone too
    }
    // A new report starts folded.
    view.show_all_folds(true);
    show_all(view, three_folds());
    EXPECT_FALSE(view.folds_shown());
    EXPECT_EQ(open_in(view.left()), "");
    EXPECT_EQ(open_in(view.right()), "");
    // Without folds there is nothing to show.
    view.show_message("Comparing...");
    view.show_all_folds(true);
    EXPECT_FALSE(view.folds_shown());
}

TEST_F(DiffViewFoldTest, TheListenerHearsEveryChangeOfTheFolds) {
    DiffView view;
    std::vector<std::string> heard;
    view.set_folds_listener([&] { heard.push_back(state_of(view)); });
    const DiffReport report = three_folds();
    bool done = false;
    std::size_t heard_at_done = 0;
    view.show(report, [&] {
        heard_at_done = heard.size();
        done = true;
    });
    EXPECT_TRUE(heard.empty()); // there were no folds before
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(heard, (std::vector<std::string>{"3 folded"}));
    EXPECT_EQ(heard_at_done, 1U); // before `done`
    view.open_fold(1);
    view.open_fold(1);
    view.show_all_folds(true);
    view.show_all_folds(false);
    EXPECT_EQ(heard, (std::vector<std::string>{"3 folded", "3 folded", "3 shown", "3 folded"}));
    // A new report forgets the folds at once, then has its own; a message forgets them.
    heard.clear();
    show_all(view, report);
    view.show_message("Comparing...");
    view.show_message("Comparing again...");
    show_all(view, report_of("same\n", "same\n"));
    show_all(view, problem_report());
    view.show_all_folds(true);
    view.open_fold(0);
    EXPECT_EQ(heard, (std::vector<std::string>{"0 folded", "3 folded", "0 folded"}));
    // A listener set later replaces the first; an empty one is allowed.
    int later = 0;
    view.set_folds_listener([&later] { ++later; });
    show_all(view, report);
    EXPECT_EQ(later, 1);
    EXPECT_EQ(heard.size(), 3U);
    view.set_folds_listener({});
    view.show_message("Comparing...");
    EXPECT_EQ(later, 1);
}

TEST_F(DiffViewFoldTest, BothPanesKeepTheSameTopRowWhenFoldsOpenOrClose) {
    // 400 lines with a change every 40: eleven folds.
    const DiffReport report = changes_every(400, 40);
    ASSERT_EQ(report.layout.folds.size(), 11U);
    DiffView view;
    Shown shown(view.widget());
    show_settled(view, report);
    DiffPane& left = view.left();
    const std::size_t row = report.layout.changes[5].row_begin;
    gtk_adjustment_set_value(down(left), top_of(left, row));
    ASSERT_TRUE(spin_until([&] { return on_top(view, row); }));
    const int folded_top = top_of(left, row);
    // The panes do not scroll: no scroll waits, and `row` comes to the top of both and stays
    // there once nothing moves any more.
    const auto stays_on_top = [&] {
        if (view.left().scrolling() || view.right().scrolling() ||
            !spin_until([&] { return on_top(view, row); })) {
            return false;
        }
        return still(view) && on_top(view, row);
    };
    view.open_fold(2); // above the top
    EXPECT_TRUE(stays_on_top());
    EXPECT_GT(top_of(left, row), folded_top);
    view.open_fold(8); // below it
    EXPECT_TRUE(stays_on_top());
    view.show_all_folds(true);
    EXPECT_TRUE(stays_on_top());
    view.show_all_folds(false);
    EXPECT_TRUE(stays_on_top());
    EXPECT_EQ(top_of(left, row), folded_top);
}

TEST_F(DiffViewFoldTest, ALargeFoldedReportScrollsToALaterChange) {
    // 30,000 lines with a change every 2,500: twelve changes, nearly all of the text folded.
    const DiffReport report = changes_every(30000, 2500);
    ASSERT_EQ(report.layout.changes.size(), 12U);
    DiffView view;
    Shown shown(view.widget());
    show_settled(view, report);
    for (int move = 0; move < 7; ++move) {
        view.next_change();
    }
    ASSERT_EQ(view.current_change(), 7U);
    const std::size_t row = report.layout.changes[7].row_begin;
    EXPECT_TRUE(spin_until([&] {
        return !view.left().scrolling() && !view.right().scrolling() &&
               at_quarter(view.left(), row) && at_quarter(view.right(), row) &&
               top_row(view.left()) == top_row(view.right());
    }));
}

} // namespace
