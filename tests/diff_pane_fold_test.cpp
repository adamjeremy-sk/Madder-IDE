// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a diff pane's folds on a real display (the tests skip without one): folded when its text
// is in, the folds tagged in batches, one fold opened, all shown and folded again, a new text, a
// click on a marker, the pointer over it, and the marker's colours in both looks.

#include "ui/diff_pane.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/diff_job.h"
#include "core/editor_look.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_resource.h"

namespace {

using diff_pane_harness::buffer_of;
using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using diff_pixels::row_place;
using diff_pixels::spin_until;
using vermilion::DiffFold;
using vermilion::DiffReport;
using vermilion::EditorLook;
using vermilion::PaneSide;
using vermilion::ui::DiffPane;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffPaneFoldTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-pane-fold-XXXXXX", nullptr);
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

// 60 lines with line 20 and line 40 changed: three folds, the rows 1 to 17 behind the marker row 0,
// 26 to 38 behind 25, and 47 to 62 behind 46 (to the end of the text).
DiffReport three_folds() {
    std::string left;
    std::string right;
    for (int n = 0; n < 60; ++n) {
        left += "line " + std::to_string(n) + "\n";
        right += (n == 20 || n == 40 ? "changed " : "line ") + std::to_string(n) + "\n";
    }
    return report_of(left, right);
}

// Fills `pane` with the left side of `report` and waits for its `done`.
void fill(DiffPane& pane, const DiffReport& report) {
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    run_until(done);
    ASSERT_TRUE(done);
}

GtkTextView* text_view(DiffPane& pane) {
    return GTK_TEXT_VIEW(pane.view());
}

int height(DiffPane& pane, std::size_t row) {
    int top = 0;
    int high = 0;
    row_place(text_view(pane), static_cast<int>(row), top, high);
    return high;
}

// Waits until the rows of `report`'s folds have the heights they have when the folds `open` are
// open and the others closed: an open fold's marker row has none and its rows have one; a closed
// fold's marker row has one and its rows none, except the last row of the text, which GTK always
// lays out (amendment A13). Rows outside folds have a height. True when they got there.
bool folded_as(DiffPane& pane, const DiffReport& report, const std::vector<bool>& open) {
    const std::size_t rows = report.layout.rows.size();
    return spin_until([&] {
        std::vector<int> want(rows, 1); // 1: a height, 0: none
        for (std::size_t index = 0; index < report.layout.folds.size(); ++index) {
            const DiffFold& fold = report.layout.folds[index];
            want[fold.marker] = open[index] ? 0 : 1;
            for (std::size_t row = fold.begin; row < fold.end; ++row) {
                want[row] = open[index] || row + 1 == rows ? 1 : 0;
            }
        }
        for (std::size_t row = 0; row < rows; ++row) {
            if ((height(pane, row) > 0 ? 1 : 0) != want[row]) {
                return false;
            }
        }
        return true;
    });
}

// The middle of `row` in the view's widget coordinates, a little in from the left edge.
std::pair<double, double> middle_of(DiffPane& pane, std::size_t row) {
    int top = 0;
    int high = 0;
    row_place(text_view(pane), static_cast<int>(row), top, high);
    return {20.0, top + high / 2.0};
}

std::string cursor_name(DiffPane& pane) {
    GdkCursor* cursor = gtk_widget_get_cursor(pane.view());
    return cursor == nullptr ? std::string() : std::string(gdk_cursor_get_name(cursor));
}

// The controller of `view` named `name`.
GObject* controller(GtkWidget* view, const char* name) {
    GListModel* controllers = gtk_widget_observe_controllers(view);
    GObject* found = nullptr;
    for (guint i = 0; i < g_list_model_get_n_items(controllers) && found == nullptr; ++i) {
        GObject* item = static_cast<GObject*>(g_list_model_get_item(controllers, i));
        const char* item_name = gtk_event_controller_get_name(GTK_EVENT_CONTROLLER(item));
        if (item_name != nullptr && std::string(item_name) == name) {
            found = item;
        }
        g_object_unref(item); // the view still holds it
    }
    g_object_unref(controllers);
    return found;
}

// The text colour and the colour behind the text of the tag that gives `row` of the buffer shown a
// text colour (the marker tag on a marker row), as "rgb(...)"; empty texts when no tag does.
std::pair<std::string, std::string> marker_colours(DiffPane& pane, std::size_t row) {
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_line(buffer_of(pane), &at, static_cast<int>(row));
    std::pair<std::string, std::string> found;
    GSList* tags = gtk_text_iter_get_tags(&at);
    for (GSList* item = tags; item != nullptr; item = item->next) {
        gboolean set = FALSE;
        GdkRGBA* text = nullptr;
        GdkRGBA* behind = nullptr;
        g_object_get(item->data, "foreground-set", &set, "foreground-rgba", &text,
                     "background-rgba", &behind, nullptr);
        if (set != FALSE && text != nullptr && behind != nullptr) {
            gchar* a = gdk_rgba_to_string(text);
            gchar* b = gdk_rgba_to_string(behind);
            found = {a, b};
            g_free(a);
            g_free(b);
        }
        if (text != nullptr) {
            gdk_rgba_free(text);
        }
        if (behind != nullptr) {
            gdk_rgba_free(behind);
        }
    }
    g_slist_free(tags);
    return found;
}

TEST_F(DiffPaneFoldTest, ATextIsShownWithEveryFoldClosed) {
    const DiffReport report = three_folds();
    ASSERT_EQ(report.layout.folds.size(), 3U);
    ASSERT_EQ(report.layout.folds[2].end, report.layout.rows.size());
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    EXPECT_EQ(pane.fold_count(), 0U);
    bool tagged_at_done = false;
    bool done = false;
    pane.show(report.left_text, report.layout, [&] {
        // Every fold is tagged before the buffer is shown: a hidden row is already invisible.
        GtkTextIter at;
        gtk_text_buffer_get_iter_at_line(buffer_of(pane), &at, 30);
        GSList* tags = gtk_text_iter_get_tags(&at);
        for (GSList* item = tags; item != nullptr; item = item->next) {
            gboolean invisible = FALSE;
            g_object_get(item->data, "invisible", &invisible, nullptr);
            tagged_at_done = tagged_at_done || invisible != FALSE;
        }
        g_slist_free(tags);
        done = true;
    });
    EXPECT_EQ(pane.fold_count(), 0U); // not while it fills
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_TRUE(tagged_at_done);
    EXPECT_EQ(pane.fold_count(), 3U);
    EXPECT_FALSE(pane.folds_shown());
    for (std::size_t index = 0; index < 3; ++index) {
        EXPECT_FALSE(pane.fold_open(index)) << index;
    }
    EXPECT_FALSE(pane.fold_open(3));
    EXPECT_TRUE(folded_as(pane, report, {false, false, false}));
}

TEST_F(DiffPaneFoldTest, TheFoldsAreTaggedInBatchesAfterTheText) {
    // 1,200 changes, one every 17 lines: 1,201 folds of 10 rows or more, after a text that fills
    // in one slice.
    std::string left;
    std::string right;
    for (int n = 0; n < 1200 * 17 + 16; ++n) {
        left += "line " + std::to_string(n) + "\n";
        right += (n % 17 == 16 ? "changed " : "line ") + std::to_string(n) + "\n";
    }
    const DiffReport report = report_of(left, right);
    ASSERT_EQ(report.layout.folds.size(), 1201U);
    ASSERT_LT(report.left_text.size(), vermilion::kDiffFillSlice);
    DiffPane pane(PaneSide::Left);
    // An idle source of the fill's own priority runs once with each of the fill's idle calls.
    int calls = 0;
    std::pair<DiffPane*, int*> counting{&pane, &calls};
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    g_idle_add_full(
        G_PRIORITY_DEFAULT_IDLE,
        [](gpointer data) -> gboolean {
            auto* counted = static_cast<std::pair<DiffPane*, int*>*>(data);
            ++*counted->second;
            return counted->first->filling() ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
        },
        &counting, nullptr);
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(calls, 4); // the text, then 512, 512 and 177 folds
    EXPECT_EQ(pane.fold_count(), 1201U);
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_line(buffer_of(pane), &at,
                                     static_cast<int>(report.layout.folds[1200].begin));
    GSList* tags = gtk_text_iter_get_tags(&at);
    EXPECT_NE(tags, nullptr); // the last fold is tagged too
    g_slist_free(tags);
}

TEST_F(DiffPaneFoldTest, OpeningAFoldShowsItsRowsAndHidesItsMarker) {
    const DiffReport report = three_folds();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    pane.open_fold(1);
    EXPECT_TRUE(pane.fold_open(1));
    EXPECT_FALSE(pane.fold_open(0) || pane.fold_open(2));
    EXPECT_FALSE(pane.folds_shown());
    EXPECT_TRUE(folded_as(pane, report, {false, true, false}));
    pane.open_fold(1); // already open: nothing
    pane.open_fold(3); // no such fold: nothing
    pane.open_fold(2);
    EXPECT_TRUE(folded_as(pane, report, {false, true, true}));
}

TEST_F(DiffPaneFoldTest, ShowAllOpensEveryFoldAndFoldingAgainClosesThemAll) {
    const DiffReport report = three_folds();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    pane.open_fold(0);
    pane.show_all_folds(true);
    EXPECT_TRUE(pane.folds_shown());
    for (std::size_t index = 0; index < 3; ++index) {
        EXPECT_TRUE(pane.fold_open(index)) << index;
    }
    EXPECT_TRUE(folded_as(pane, report, {true, true, true}));
    pane.show_all_folds(false);
    EXPECT_FALSE(pane.folds_shown());
    for (std::size_t index = 0; index < 3; ++index) {
        EXPECT_FALSE(pane.fold_open(index)) << index; // the one opened alone too
    }
    EXPECT_TRUE(folded_as(pane, report, {false, false, false}));
    // Opened after Show All and folding again, a marker has no height (amendment A13).
    pane.open_fold(1);
    EXPECT_TRUE(folded_as(pane, report, {false, true, false}));
}

TEST_F(DiffPaneFoldTest, ANewTextOrClearForgetsTheFolds) {
    const DiffReport report = three_folds();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    pane.open_fold(1);
    pane.show_all_folds(true);
    fill(pane, report);
    EXPECT_EQ(pane.fold_count(), 3U);
    EXPECT_FALSE(pane.folds_shown());
    EXPECT_FALSE(pane.fold_open(1));
    EXPECT_TRUE(folded_as(pane, report, {false, false, false}));
    pane.clear();
    EXPECT_EQ(pane.fold_count(), 0U);
    EXPECT_FALSE(pane.folds_shown());
    pane.show_all_folds(true); // no folds: nothing
    EXPECT_FALSE(pane.folds_shown());
    pane.open_fold(0);
    EXPECT_FALSE(pane.fold_open(0));
}

TEST_F(DiffPaneFoldTest, AClickOnTheMarkerOfAClosedFoldCallsTheListener) {
    const DiffReport report = three_folds();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    ASSERT_TRUE(folded_as(pane, report, {false, false, false}));
    std::vector<std::size_t> clicked;
    pane.set_fold_listener([&clicked](std::size_t index) { clicked.push_back(index); });
    auto at = middle_of(pane, 25);
    EXPECT_TRUE(pane.click_at(at.first, at.second));
    at = middle_of(pane, 0);
    EXPECT_TRUE(pane.click_at(at.first, at.second));
    EXPECT_EQ(clicked, (std::vector<std::size_t>{1, 0}));
    EXPECT_FALSE(pane.fold_open(1)); // the pane opens nothing itself
    at = middle_of(pane, 21);
    EXPECT_FALSE(pane.click_at(at.first, at.second));                            // a row of text
    EXPECT_FALSE(pane.click_at(20.0, gtk_widget_get_height(pane.view()) - 2.0)); // below the text
    // The click controller of the view calls click_at().
    GObject* click = controller(pane.view(), vermilion::ui::kDiffPaneClickController);
    ASSERT_NE(click, nullptr);
    at = middle_of(pane, 25);
    g_signal_emit_by_name(click, "released", 1, at.first, at.second);
    EXPECT_EQ(clicked.size(), 3U);
    // Not while text is selected, and not on the marker of an open fold.
    GtkTextIter from;
    GtkTextIter to;
    gtk_text_buffer_get_iter_at_line(buffer_of(pane), &from, 21);
    gtk_text_buffer_get_iter_at_line(buffer_of(pane), &to, 22);
    gtk_text_buffer_select_range(buffer_of(pane), &from, &to);
    EXPECT_FALSE(pane.click_at(at.first, at.second));
    gtk_text_buffer_select_range(buffer_of(pane), &from, &from);
    pane.open_fold(1);
    ASSERT_TRUE(folded_as(pane, report, {false, true, false}));
    EXPECT_FALSE(pane.click_at(at.first, at.second));
    pane.set_fold_listener(nullptr);
    at = middle_of(pane, 0);
    EXPECT_TRUE(pane.click_at(at.first, at.second)); // no listener: found, nothing called
    EXPECT_EQ(clicked.size(), 3U);
}

TEST_F(DiffPaneFoldTest, ThePointerIsAHandOverTheMarkerOfAClosedFold) {
    const DiffReport report = three_folds();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    EXPECT_EQ(cursor_name(pane), "text");
    fill(pane, report);
    ASSERT_TRUE(folded_as(pane, report, {false, false, false}));
    auto at = middle_of(pane, 25);
    pane.hover_at(at.first, at.second);
    EXPECT_TRUE(pane.pointer_on_marker());
    EXPECT_EQ(cursor_name(pane), "pointer");
    const auto text_at = middle_of(pane, 22);
    pane.hover_at(text_at.first, text_at.second);
    EXPECT_FALSE(pane.pointer_on_marker());
    EXPECT_EQ(cursor_name(pane), "text");
    GObject* motion = controller(pane.view(), vermilion::ui::kDiffPaneMotionController);
    ASSERT_NE(motion, nullptr);
    g_signal_emit_by_name(motion, "motion", at.first, at.second);
    EXPECT_EQ(cursor_name(pane), "pointer");
    g_signal_emit_by_name(motion, "leave");
    EXPECT_FALSE(pane.pointer_on_marker());
    EXPECT_EQ(cursor_name(pane), "text");
    pane.hover_at(at.first, at.second);
    pane.clear(); // a new text puts the text pointer back
    EXPECT_EQ(cursor_name(pane), "text");
}

TEST_F(DiffPaneFoldTest, TheMarkerColoursFollowTheLook) {
    const DiffReport report = three_folds();
    DiffPane pane(PaneSide::Left);
    Shown shown(pane.widget());
    fill(pane, report);
    // The built-in light colours until apply_look().
    EXPECT_EQ(marker_colours(pane, 25),
              std::make_pair(std::string("rgb(80,80,80)"), std::string("rgb(207,207,207)")));
    EXPECT_EQ(marker_colours(pane, 22).first, ""); // a row of text has none
    EditorLook dark;
    dark.dark = true;
    pane.apply_look(dark);
    EXPECT_EQ(marker_colours(pane, 25),
              std::make_pair(std::string("rgb(180,180,180)"), std::string("rgb(60,60,60)")));
    // A text filled after the look takes its colours...
    fill(pane, report);
    EXPECT_EQ(marker_colours(pane, 0),
              std::make_pair(std::string("rgb(180,180,180)"), std::string("rgb(60,60,60)")));
    // ...and so does one that is filling while the look changes.
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    pane.apply_look(EditorLook{});
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_EQ(marker_colours(pane, 46),
              std::make_pair(std::string("rgb(80,80,80)"), std::string("rgb(207,207,207)")));
}

} // namespace
