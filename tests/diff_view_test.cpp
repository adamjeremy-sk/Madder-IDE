// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff view on a real display (the tests skip without one): its parts, a report in
// its panes and status line, the titles, messages, the look and the sizes of its text areas.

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

#include "core/diff_fill.h"
#include "core/diff_job.h"
#include "core/diff_messages.h"
#include "core/editor_look.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_resource.h"
#include "ui/diff_text_view.h"

namespace {

using diff_pane_harness::buffer_of;
using diff_pane_harness::kLeft;
using diff_pane_harness::kRight;
using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using diff_pane_harness::text_of;
using diff_pixels::spin;
using vermilion::DiffReport;
using vermilion::PaneSide;
using vermilion::ReportKind;
using vermilion::ShadeRun;
using vermilion::ui::diff_text_view_paint;
using vermilion::ui::DiffView;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffViewTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-view-XXXXXX", nullptr);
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

std::string describe(const std::vector<ShadeRun>& runs) {
    std::string out;
    for (const ShadeRun& run : runs) {
        out += std::to_string(static_cast<int>(run.shade)) + ":" + std::to_string(run.begin) + "-" +
               std::to_string(run.end) + " ";
    }
    return out;
}

// The runs that `pane` paints.
std::string painted(vermilion::ui::DiffPane& pane) {
    const vermilion::ui::DiffPaint* paint = diff_text_view_paint(pane.view());
    return paint != nullptr ? describe(paint->runs) : "(no paint)";
}

// The children of `widget`, in order.
std::vector<GtkWidget*> children_of(GtkWidget* widget) {
    std::vector<GtkWidget*> found;
    for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        found.push_back(child);
    }
    return found;
}

// A report that says why the sides cannot be compared.
DiffReport problem_report() {
    DiffReport report;
    report.kind = ReportKind::Problem;
    report.message = vermilion::missing_message(vermilion::kDiskName);
    return report;
}

// About `bytes` bytes of numbered lines, the last one without its LF.
std::string lines_of(std::size_t bytes) {
    std::string text;
    for (std::size_t line = 0; text.size() < bytes; ++line) {
        text += "line " + std::to_string(line) + " of a long text that fills a pane slowly\n";
    }
    text.pop_back();
    return text;
}

// Shows `report` and runs the main loop until both panes have their text.
void show_all(DiffView& view, const DiffReport& report) {
    bool done = false;
    view.show(report, [&done] { done = true; });
    run_until(done);
    EXPECT_TRUE(done);
}

// Runs the main loop while the left pane fills, for at most 10 seconds.
void fill_left(DiffView& view) {
    const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (view.left().filling() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
}

TEST_F(DiffViewTest, ANewViewHoldsTwoEmptyColumnsUnderTheirTitlesThenTheStatusLine) {
    DiffView view;
    EXPECT_EQ(view.left_title() + view.right_title() + view.message() + view.formats(), "");
    EXPECT_FALSE(view.formats_shown());
    EXPECT_FALSE(view.filling());
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.left())), 0);
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.right())), 0);
    const std::vector<GtkWidget*> parts = children_of(view.widget());
    ASSERT_EQ(parts.size(), 3U);
    EXPECT_FALSE(gtk_widget_get_visible(parts[0])); // the note, above the titles
    GtkWidget* row = parts[1];
    GtkWidget* status = parts[2];
    ASSERT_TRUE(GTK_IS_BOX(row));
    EXPECT_TRUE(gtk_box_get_homogeneous(GTK_BOX(row)));
    const std::vector<GtkWidget*> columns = children_of(row);
    ASSERT_EQ(columns.size(), 2U);
    const std::vector<GtkWidget*> left = children_of(columns[0]);
    const std::vector<GtkWidget*> right = children_of(columns[1]);
    ASSERT_EQ(left.size(), 2U);
    ASSERT_EQ(right.size(), 2U);
    EXPECT_EQ(left[1], view.left().widget());
    EXPECT_EQ(right[1], view.right().widget());
    for (GtkWidget* title : {left[0], right[0]}) {
        ASSERT_TRUE(GTK_IS_LABEL(title));
        EXPECT_EQ(gtk_label_get_ellipsize(GTK_LABEL(title)), PANGO_ELLIPSIZE_MIDDLE);
    }
    view.set_titles("On disk: a.txt (12:04:31)", "In the editor: a.txt (12:04:31)");
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(left[0])), "On disk: a.txt (12:04:31)");
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(right[0])), "In the editor: a.txt (12:04:31)");
    EXPECT_TRUE(gtk_widget_has_css_class(view.left().widget(), "vm-editor-well"));
    EXPECT_TRUE(gtk_widget_has_css_class(view.right().widget(), "vm-editor-well"));
    EXPECT_TRUE(gtk_widget_has_css_class(status, "vm-statusbar"));
    const std::vector<GtkWidget*> panels = children_of(status);
    ASSERT_EQ(panels.size(), 2U);
    EXPECT_TRUE(gtk_widget_has_css_class(panels[0], "vm-status-message"));
    EXPECT_EQ(gtk_label_get_ellipsize(GTK_LABEL(panels[0])), PANGO_ELLIPSIZE_END);
    EXPECT_TRUE(gtk_widget_has_css_class(panels[1], "vm-status-panel"));
    EXPECT_FALSE(gtk_widget_get_visible(panels[1]));
}

TEST_F(DiffViewTest, TheLeftColumnIsLeftAndBothHaveTheSameWidthAboveTheStatusLine) {
    DiffView view;
    Shown shown(view.widget());
    graphene_rect_t left;
    graphene_rect_t right;
    graphene_rect_t status;
    ASSERT_TRUE(gtk_widget_compute_bounds(view.left().widget(), view.widget(), &left));
    ASSERT_TRUE(gtk_widget_compute_bounds(view.right().widget(), view.widget(), &right));
    ASSERT_TRUE(gtk_widget_compute_bounds(gtk_widget_get_last_child(view.widget()), view.widget(),
                                          &status));
    EXPECT_LT(left.origin.x + left.size.width, right.origin.x + 1.0f);
    EXPECT_EQ(left.size.width, right.size.width);
    EXPECT_GT(left.size.width, 150.0f);
    EXPECT_EQ(left.origin.y, right.origin.y);
    EXPECT_LE(left.origin.y + left.size.height, status.origin.y);
}

TEST_F(DiffViewTest, ADifferentReportFillsBothPanesAndTheStatusLine) {
    const DiffReport report = report_of(kLeft, kRight);
    ASSERT_EQ(report.kind, ReportKind::Different);
    DiffView view;
    bool done = false;
    view.show(report, [&done] { done = true; });
    // The status line at once, the texts later.
    EXPECT_EQ(view.message(), report.message);
    EXPECT_EQ(view.message(), "Change 1 of 2: lines 14 to 15 in the editor, line 14 in the editor");
    EXPECT_EQ(view.formats(), report.formats);
    EXPECT_EQ(view.formats(), "UTF-8, LF on both sides");
    EXPECT_TRUE(view.formats_shown());
    EXPECT_FALSE(done);
    EXPECT_TRUE(view.filling());
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.left())), 0);
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_FALSE(view.filling());
    EXPECT_EQ(text_of(buffer_of(view.left())), report.left_text);
    EXPECT_EQ(text_of(buffer_of(view.right())), report.right_text);
    EXPECT_EQ(painted(view.left()), describe(vermilion::shade_runs(report.layout, PaneSide::Left)));
    EXPECT_EQ(painted(view.right()),
              describe(vermilion::shade_runs(report.layout, PaneSide::Right)));
}

TEST_F(DiffViewTest, AnIdenticalReportShowsBothTextsAndSaysSo) {
    const DiffReport report = report_of("same\ntext\n", "same\ntext\n");
    ASSERT_EQ(report.kind, ReportKind::Identical);
    DiffView view;
    bool done = false;
    view.show(report, [&done] { done = true; });
    EXPECT_EQ(view.message(), "The two texts are identical.");
    EXPECT_EQ(view.formats(), "UTF-8, LF on both sides");
    EXPECT_TRUE(view.formats_shown());
    run_until(done);
    ASSERT_TRUE(done);
    // A pane's text has no LF after its last row.
    EXPECT_EQ(text_of(buffer_of(view.left())), "same\ntext");
    EXPECT_EQ(text_of(buffer_of(view.right())), "same\ntext");
}

TEST_F(DiffViewTest, AProblemEmptiesThePanesAndHidesTheFormats) {
    DiffView view;
    show_all(view, report_of(kLeft, kRight));
    bool done = false;
    view.show(problem_report(), [&done] { done = true; });
    EXPECT_FALSE(done);
    EXPECT_EQ(view.message(), "Cannot compare: the file on disk is missing.");
    EXPECT_FALSE(view.formats_shown());
    EXPECT_EQ(view.formats(), "");
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.left())), 0);
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.right())), 0);
    EXPECT_EQ(painted(view.left()) + painted(view.right()), "");
}

TEST_F(DiffViewTest, ACancelledReportChangesNothingAndIsNeverDone) {
    const DiffReport report = report_of(kLeft, kRight);
    DiffView view;
    show_all(view, report);
    int calls = 0;
    view.show(DiffReport{}, [&calls] { ++calls; });
    EXPECT_FALSE(view.filling());
    spin(200);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(view.message(), report.message);
    EXPECT_TRUE(view.formats_shown());
    EXPECT_EQ(text_of(buffer_of(view.left())), report.left_text);
    EXPECT_EQ(text_of(buffer_of(view.right())), report.right_text);
}

TEST_F(DiffViewTest, DoneComesOnceWhenBothPanesHaveTheirText) {
    // The right text takes many slices, so the left pane is done long before it.
    DiffReport report = report_of("short\n", lines_of(2 * 1024 * 1024));
    ASSERT_EQ(report.kind, ReportKind::Different);
    DiffView view;
    int calls = 0;
    bool both = false;
    view.show(report, [&] {
        ++calls;
        both = !view.filling() && text_of(buffer_of(view.right())) == report.right_text;
    });
    EXPECT_EQ(calls, 0);
    fill_left(view);
    ASSERT_FALSE(view.left().filling());
    EXPECT_TRUE(view.right().filling());
    EXPECT_TRUE(view.filling());
    EXPECT_EQ(calls, 0);
    const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (calls == 0 && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(both);
    spin(100);
    EXPECT_EQ(calls, 1);
}

TEST_F(DiffViewTest, ASecondReportStopsTheFirstEvenWithOnePaneDone) {
    const DiffReport first = report_of("short\n", lines_of(2 * 1024 * 1024));
    const DiffReport second = report_of("one\ntwo\n", "one\n2\n");
    DiffView view;
    int first_calls = 0;
    view.show(first, [&first_calls] { ++first_calls; });
    fill_left(view);
    ASSERT_TRUE(view.right().filling());
    int second_calls = 0;
    bool both = false;
    bool done = false;
    view.show(second, [&] {
        ++second_calls;
        both = !view.filling() && text_of(buffer_of(view.left())) == second.left_text &&
               text_of(buffer_of(view.right())) == second.right_text;
        done = true;
    });
    EXPECT_EQ(view.message(), second.message);
    run_until(done);
    spin(200);
    EXPECT_EQ(first_calls, 0);
    EXPECT_EQ(second_calls, 1);
    EXPECT_TRUE(both);
}

// What the first done of the test below holds: one reference, so std::function keeps the done
// inside itself, and a view that ran its done in place while the done showed again would run the
// rest of the first done on what the second one holds.
struct Again {
    DiffView* view = nullptr;
    const DiffReport* second = nullptr;
    int first_calls = 0;
    bool second_done = false;
};

TEST_F(DiffViewTest, ADoneThatShowsAgainGetsItsReportShown) {
    const DiffReport first = report_of(kLeft, kRight);
    const DiffReport second = report_of("one\ntwo\n", "one\n2\n");
    DiffView view;
    Again again;
    again.view = &view;
    again.second = &second;
    view.show(first, [&again] {
        again.view->show(*again.second, [done = &again.second_done] { *done = true; });
        ++again.first_calls;
    });
    run_until(again.second_done);
    ASSERT_TRUE(again.second_done);
    spin(100);
    EXPECT_EQ(again.first_calls, 1);
    EXPECT_EQ(view.message(), second.message);
    EXPECT_EQ(text_of(buffer_of(view.left())), second.left_text);
    EXPECT_EQ(text_of(buffer_of(view.right())), second.right_text);
}

TEST_F(DiffViewTest, AMessageStopsTheFillsEmptiesThePanesAndKeepsTheTitles) {
    DiffView view;
    view.set_titles("left title", "right title");
    show_all(view, report_of(kLeft, kRight));
    int calls = 0;
    view.show(report_of("short\n", lines_of(1024 * 1024)), [&calls] { ++calls; });
    g_main_context_iteration(nullptr, FALSE);
    view.show_message("Comparing...");
    EXPECT_FALSE(view.filling());
    spin(200);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(view.message(), "Comparing...");
    EXPECT_FALSE(view.formats_shown());
    EXPECT_EQ(view.formats(), "");
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.left())), 0);
    EXPECT_EQ(gtk_text_buffer_get_char_count(buffer_of(view.right())), 0);
    EXPECT_EQ(painted(view.left()) + painted(view.right()), "");
    EXPECT_EQ(view.left_title(), "left title");
    EXPECT_EQ(view.right_title(), "right title");
}

TEST_F(DiffViewTest, TheLookReachesBothPanes) {
    DiffView view;
    vermilion::EditorLook look;
    look.dark = true;
    look.tab_width = 8;
    view.apply_look(look);
    for (vermilion::ui::DiffPane* pane : {&view.left(), &view.right()}) {
        GtkSourceStyleScheme* scheme =
            gtk_source_buffer_get_style_scheme(GTK_SOURCE_BUFFER(buffer_of(*pane)));
        ASSERT_NE(scheme, nullptr);
        EXPECT_STREQ(gtk_source_style_scheme_get_id(scheme), "vermilion-classic-dark");
        EXPECT_EQ(gtk_source_view_get_tab_width(GTK_SOURCE_VIEW(pane->view())), 8U);
    }
}

TEST_F(DiffViewTest, TheTextSizesAreLinesAndColumnsOfThePanesFontAndItsMargins) {
    DiffView view;
    Shown shown(view.widget());
    show_all(view, report_of(std::string(100, '0') + "\n1\n2\n", std::string(100, '0') + "\n"));
    ASSERT_TRUE(diff_pixels::wait_drawn(view.left().view()));
    GtkTextView* text = GTK_TEXT_VIEW(view.left().view());
    GtkTextBuffer* buffer = buffer_of(view.left());
    // The height of the first line as the view lays it out.
    GtkTextIter at;
    gtk_text_buffer_get_start_iter(buffer, &at);
    int top = 0;
    int line = 0;
    gtk_text_view_get_line_yrange(text, &at, &top, &line);
    ASSERT_GT(line, 5);
    const int down = gtk_text_view_get_top_margin(text) + gtk_text_view_get_bottom_margin(text);
    EXPECT_EQ(view.text_height(1), line + down);
    EXPECT_EQ(view.text_height(36), 36 * line + down);
    // Where the 81st column begins (the x of a place counts the left margin): 80 columns and
    // room for one more.
    GdkRectangle place;
    gtk_text_buffer_get_iter_at_offset(buffer, &at, 81);
    gtk_text_view_get_iter_location(text, &at, &place);
    const int right = gtk_text_view_get_right_margin(text);
    EXPECT_NEAR(view.text_width(80) - right, place.x, 1);
    gtk_text_buffer_get_iter_at_offset(buffer, &at, 1);
    gtk_text_view_get_iter_location(text, &at, &place);
    EXPECT_NEAR(view.text_width(0) - right, place.x, 1);
}

} // namespace
