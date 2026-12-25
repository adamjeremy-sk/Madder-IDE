// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff text view on a real display (the tests skip without one): the colours it
// paints across its rows, read back from the pixels of the view rendered to an image.

#include "ui/diff_text_view.h"

#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_fill.h"
#include "diff_pixels.h"

namespace {

using diff_pixels::rgba;
using diff_pixels::spin;
using vermilion::RowShade;
using vermilion::ShadeRun;
using vermilion::ui::diff_text_view_new;
using vermilion::ui::diff_text_view_paint;
using vermilion::ui::diff_text_view_set_paint;
using vermilion::ui::DiffPaint;
using vermilion::ui::is_diff_text_view;

bool g_display = false;

// A paint with plain, distinct colours and the given runs.
DiffPaint paint_of(std::vector<ShadeRun> runs) {
    DiffPaint paint;
    paint.runs = std::move(runs);
    paint.colours[static_cast<std::size_t>(RowShade::Removed)] = rgba("#FF0000");
    paint.colours[static_cast<std::size_t>(RowShade::Added)] = rgba("#00FF00");
    paint.colours[static_cast<std::size_t>(RowShade::Changed)] = rgba("#0000FF");
    paint.colours[static_cast<std::size_t>(RowShade::Filler)] = rgba("#808080");
    paint.colours[static_cast<std::size_t>(RowShade::Marker)] = rgba("#404040");
    return paint;
}

// A window 400 by 300 pixels holding one diff text view, inside a scrolled window, with `text`;
// drawn before the constructor returns.
class Shown {
public:
    explicit Shown(const std::string& text) {
        window_ = gtk_window_new();
        gtk_window_set_default_size(GTK_WINDOW(window_), 400, 300);
        GtkWidget* scrolled = gtk_scrolled_window_new();
        view_ = diff_text_view_new();
        gtk_text_view_set_monospace(GTK_TEXT_VIEW(view_), TRUE);
        gtk_text_buffer_set_text(buffer(), text.c_str(), -1);
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), view_);
        gtk_window_set_child(GTK_WINDOW(window_), scrolled);
        gtk_window_present(GTK_WINDOW(window_));
        diff_pixels::wait_drawn(view_);
    }
    ~Shown() { gtk_window_destroy(GTK_WINDOW(window_)); }
    Shown(const Shown&) = delete;
    Shown& operator=(const Shown&) = delete;

    GtkWidget* view() const { return view_; }
    GtkTextView* text() const { return GTK_TEXT_VIEW(view_); }
    GtkTextBuffer* buffer() const { return gtk_text_view_get_buffer(text()); }
    std::string pixel(int x, int row) const { return diff_pixels::row_pixel(text(), x, row); }

    // Scrolls so that `row` is in the middle of the view, drawn there. GTK can move the view again
    // while it first lays out the text, so the scroll is repeated until the row stays in view.
    void scroll_to(int row) {
        GtkTextIter line;
        gtk_text_buffer_get_iter_at_line(buffer(), &line, row);
        diff_pixels::spin_until([this, row, &line] {
            gtk_text_view_scroll_to_iter(text(), &line, 0.0, TRUE, 0.0, 0.5);
            diff_pixels::wait_drawn(view_);
            return diff_pixels::row_in_view(text(), row);
        });
    }

private:
    GtkWidget* window_ = nullptr;
    GtkWidget* view_ = nullptr; // owned by the window
};

// `rows` lines "row 0" to "row N-1", each ending with an LF.
std::string numbered(int rows) {
    std::string text;
    for (int row = 0; row < rows; ++row) {
        text += "row " + std::to_string(row) + "\n";
    }
    return text;
}

class DiffTextViewTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
        }
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }
};

// Rows: 0 same, 1 a filler (empty), 2 removed, 3 a changed blank line, 4 added, 5 a marker, 6 the
// last row, an empty filler.
const char kRows[] = "same\n\nremoved\n\nadded\n42 unchanged lines\n";
const std::vector<ShadeRun> kRuns = {{RowShade::Filler, 1, 2},  {RowShade::Removed, 2, 3},
                                     {RowShade::Changed, 3, 4}, {RowShade::Added, 4, 5},
                                     {RowShade::Marker, 5, 6},  {RowShade::Filler, 6, 7}};

TEST_F(DiffTextViewTest, EveryRowOfThePaintIsColouredAcrossTheViewEmptyRowsToo) {
    Shown shown(kRows);
    const std::string plain = shown.pixel(-3, 0);
    const DiffPaint paint = paint_of(kRuns);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 0), plain);
    EXPECT_EQ(shown.pixel(-3, 1), "#808080");
    EXPECT_EQ(shown.pixel(-3, 2), "#FF0000");
    EXPECT_EQ(shown.pixel(-3, 3), "#0000FF");
    EXPECT_EQ(shown.pixel(-3, 4), "#00FF00");
    EXPECT_EQ(shown.pixel(-3, 5), "#404040");
    EXPECT_EQ(shown.pixel(-3, 6), "#808080");
    // From the left edge too, where the text begins.
    EXPECT_EQ(shown.pixel(1, 1), "#808080");
    EXPECT_EQ(shown.pixel(1, 6), "#808080");
    // The whole height of a row, so neighbouring rows of one colour make one band.
    const std::vector<std::string> grey = {"#808080", "#808080", "#808080"};
    EXPECT_EQ(diff_pixels::row_pixels(shown.text(), -3, 1), grey);
    EXPECT_EQ(diff_pixels::row_pixels(shown.text(), -3, 6), grey);
    // Row 0 has no colour: nothing is drawn for it, not even a clear rectangle.
    EXPECT_EQ(diff_pixels::rectangles_of(shown.view(), "rgba(0,0,0,0)"), 0);
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, TheTextIsDrawnOverTheColour) {
    Shown shown(kRows);
    const DiffPaint paint = paint_of(kRuns);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    // Row 2 holds "removed": some pixels along it are the text, the rest the row's colour.
    const std::vector<std::string> removed = diff_pixels::row_across(shown.text(), 2);
    const auto red = std::count(removed.begin(), removed.end(), "#FF0000");
    EXPECT_GT(red, 0);
    EXPECT_LT(red, static_cast<long>(removed.size()));
    // Row 1 is an empty filler: grey all the way across.
    const std::vector<std::string> filler = diff_pixels::row_across(shown.text(), 1);
    EXPECT_EQ(std::count(filler.begin(), filler.end(), "#808080"),
              static_cast<long>(filler.size()));
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, GtkSourceViewStillPaintsItsOwnPartOfTheLayerOverTheColours) {
    Shown shown(kRows);
    // A mark with a background: GtkSourceView paints it in the layer below the text.
    GtkSourceMarkAttributes* attributes = gtk_source_mark_attributes_new();
    const GdkRGBA mark = rgba("#FFFF00");
    gtk_source_mark_attributes_set_background(attributes, &mark);
    gtk_source_view_set_mark_attributes(GTK_SOURCE_VIEW(shown.view()), "test", attributes, 1);
    g_object_unref(attributes);
    GtkSourceBuffer* buffer = GTK_SOURCE_BUFFER(shown.buffer());
    GtkTextIter row;
    gtk_text_buffer_get_iter_at_line(shown.buffer(), &row, 0);
    gtk_source_buffer_create_source_mark(buffer, nullptr, "test", &row);
    gtk_text_buffer_get_iter_at_line(shown.buffer(), &row, 2);
    gtk_source_buffer_create_source_mark(buffer, nullptr, "test", &row);
    const DiffPaint paint = paint_of(kRuns);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 0), "#FFFF00");
    EXPECT_EQ(shown.pixel(-3, 2), "#FFFF00");
    EXPECT_EQ(shown.pixel(-3, 4), "#00FF00");
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, WithoutAPaintNothingIsPainted) {
    Shown shown(kRows);
    EXPECT_EQ(diff_text_view_paint(shown.view()), nullptr);
    const std::string plain = shown.pixel(-3, 0);
    EXPECT_EQ(shown.pixel(-3, 1), plain);
    EXPECT_EQ(shown.pixel(-3, 2), plain);
    const DiffPaint paint = paint_of(kRuns);
    diff_text_view_set_paint(shown.view(), &paint);
    EXPECT_EQ(diff_text_view_paint(shown.view()), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 2), "#FF0000");
    diff_text_view_set_paint(shown.view(), nullptr);
    EXPECT_EQ(diff_text_view_paint(shown.view()), nullptr);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 2), plain);
}

TEST_F(DiffTextViewTest, SettingThePaintAgainShowsItsNewColours) {
    Shown shown(kRows);
    DiffPaint paint = paint_of(kRuns);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    ASSERT_EQ(shown.pixel(-3, 2), "#FF0000");
    paint.colours[static_cast<std::size_t>(RowShade::Removed)] = rgba("#AA5500");
    paint.runs = {{RowShade::Removed, 0, 1}};
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 0), "#AA5500");
    EXPECT_NE(shown.pixel(-3, 2), "#FF0000");
    diff_text_view_set_paint(shown.view(), nullptr);
}

// Counts the frames the view's window paints.
void count_frame(GdkFrameClock*, gpointer data) {
    ++*static_cast<int*>(data);
}

TEST_F(DiffTextViewTest, SettingThePaintAsksForARedraw) {
    Shown shown(kRows);
    gtk_text_view_set_cursor_visible(shown.text(), FALSE);
    GdkFrameClock* clock = gtk_widget_get_frame_clock(shown.view());
    ASSERT_NE(clock, nullptr);
    int frames = 0;
    const gulong handler = g_signal_connect(clock, "paint", G_CALLBACK(count_frame), &frames);
    // Wait until the window has nothing left to paint: no frame for half a second.
    for (int tries = 0; tries < 20; ++tries) {
        frames = 0;
        spin(500);
        if (frames == 0) {
            break;
        }
    }
    ASSERT_EQ(frames, 0);
    const DiffPaint paint = paint_of(kRuns);
    diff_text_view_set_paint(shown.view(), &paint);
    EXPECT_TRUE(diff_pixels::spin_until([&frames] { return frames > 0; }));
    g_signal_handler_disconnect(clock, handler);
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, HiddenRowsArePassedOverAndTheRowsAfterThemArePainted) {
    Shown shown(numbered(60));
    // Rows 3 to 39 are hidden, as a fold hides them.
    GtkTextTag* hidden = gtk_text_buffer_create_tag(shown.buffer(), nullptr, "invisible", TRUE,
                                                    static_cast<char*>(nullptr));
    GtkTextIter begin;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_line(shown.buffer(), &begin, 3);
    gtk_text_buffer_get_iter_at_line(shown.buffer(), &end, 40);
    gtk_text_buffer_apply_tag(shown.buffer(), hidden, &begin, &end);
    const DiffPaint paint = paint_of(
        {{RowShade::Changed, 2, 10}, {RowShade::Added, 40, 41}, {RowShade::Removed, 42, 43}});
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    const std::string plain = shown.pixel(-3, 0);
    EXPECT_EQ(shown.pixel(-3, 2), "#0000FF");
    EXPECT_EQ(shown.pixel(-3, 40), "#00FF00");
    EXPECT_EQ(shown.pixel(-3, 41), plain);
    EXPECT_EQ(shown.pixel(-3, 42), "#FF0000");
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, RowsFarDownArePaintedWhenTheViewIsScrolledToThem) {
    Shown shown(numbered(300));
    const DiffPaint paint = paint_of({{RowShade::Changed, 250, 251}, {RowShade::Filler, 251, 252}});
    diff_text_view_set_paint(shown.view(), &paint);
    shown.scroll_to(250);
    EXPECT_EQ(shown.pixel(-3, 250), "#0000FF");
    EXPECT_EQ(shown.pixel(-3, 251), "#808080");
    EXPECT_NE(shown.pixel(-3, 249), "#0000FF");
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, OnlyTheRowsInViewArePainted) {
    Shown shown(numbered(2000));
    const DiffPaint paint = paint_of({{RowShade::Changed, 0, 2000}});
    diff_text_view_set_paint(shown.view(), &paint);
    shown.scroll_to(1500);
    EXPECT_EQ(shown.pixel(-3, 1500), "#0000FF");
    // The window is 300 pixels high: a few dozen rows, never the rows above or below the view.
    const int painted = diff_pixels::rectangles_of(shown.view(), "#0000FF");
    EXPECT_GT(painted, 0);
    EXPECT_LT(painted, 60);
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, ARowScrolledSidewaysIsPaintedFromTheLeftEdge) {
    // Row 1 is spaces far past the right edge, then one letter.
    Shown shown("short\n" + std::string(400, ' ') + "x\nend\n");
    const DiffPaint paint = paint_of({{RowShade::Removed, 1, 2}, {RowShade::Filler, 2, 3}});
    diff_text_view_set_paint(shown.view(), &paint);
    GtkAdjustment* sideways = gtk_scrollable_get_hadjustment(GTK_SCROLLABLE(shown.view()));
    diff_pixels::spin_until([&shown, sideways] {
        gtk_adjustment_set_value(sideways, gtk_adjustment_get_upper(sideways));
        diff_pixels::wait_drawn(shown.view());
        return gtk_adjustment_get_value(sideways) > 0.0;
    });
    ASSERT_GT(gtk_adjustment_get_value(sideways), 0.0);
    EXPECT_EQ(shown.pixel(1, 1), "#FF0000");
    EXPECT_EQ(shown.pixel(1, 2), "#808080");
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, ADiffTextViewIsAGtkSourceViewAndNothingElseIsADiffTextView) {
    GtkWidget* view = g_object_ref_sink(diff_text_view_new());
    EXPECT_TRUE(is_diff_text_view(view));
    EXPECT_TRUE(GTK_SOURCE_IS_VIEW(view));
    EXPECT_EQ(diff_text_view_paint(view), nullptr);
    GtkWidget* plain = g_object_ref_sink(gtk_source_view_new());
    EXPECT_FALSE(is_diff_text_view(plain));
    EXPECT_FALSE(is_diff_text_view(nullptr));
    g_object_unref(plain);
    g_object_unref(view);
}

TEST_F(DiffTextViewTest, ANewViewIsAFloatingReference) {
    GtkWidget* view = diff_text_view_new();
    EXPECT_TRUE(g_object_is_floating(view));
    g_object_ref_sink(view);
    g_object_unref(view);
}

// The paint of kRuns with distinct band colours, and the band from `begin` to `end`.
DiffPaint banded(std::size_t begin, std::size_t end) {
    DiffPaint paint = paint_of(kRuns);
    paint.band[static_cast<std::size_t>(RowShade::Removed)] = rgba("#800000");
    paint.band[static_cast<std::size_t>(RowShade::Added)] = rgba("#008000");
    paint.band[static_cast<std::size_t>(RowShade::Changed)] = rgba("#000080");
    paint.band[static_cast<std::size_t>(RowShade::Filler)] = rgba("#202020");
    paint.band_begin = begin;
    paint.band_end = end;
    return paint;
}

TEST_F(DiffTextViewTest, TheRowsOfTheBandTakeTheBandColoursOfTheirShades) {
    Shown shown(kRows);
    const std::string plain = shown.pixel(-3, 0);
    const DiffPaint paint = banded(1, 5);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 0), plain);
    EXPECT_EQ(shown.pixel(-3, 1), "#202020");
    EXPECT_EQ(shown.pixel(-3, 2), "#800000");
    EXPECT_EQ(shown.pixel(-3, 3), "#000080");
    EXPECT_EQ(shown.pixel(-3, 4), "#008000");
    // The rows from band_end on keep their own colours.
    EXPECT_EQ(shown.pixel(-3, 5), "#404040");
    EXPECT_EQ(shown.pixel(-3, 6), "#808080");
    // An empty row of the band is painted from the left edge too.
    EXPECT_EQ(shown.pixel(1, 1), "#202020");
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, ARowWithoutAShadeInsideTheBandIsNotPainted) {
    Shown shown(kRows);
    const std::string plain = shown.pixel(-3, 0);
    const DiffPaint paint = banded(0, 2);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 0), plain);
    EXPECT_EQ(shown.pixel(-3, 1), "#202020");
    EXPECT_EQ(shown.pixel(-3, 2), "#FF0000");
    // Nothing is drawn for row 0, not even the clear band colour of None.
    EXPECT_EQ(diff_pixels::rectangles_of(shown.view(), "rgba(0,0,0,0)"), 0);
    diff_text_view_set_paint(shown.view(), nullptr);
}

TEST_F(DiffTextViewTest, AnEmptyBandPaintsNothingAndMovingTheBandRedrawsIt) {
    Shown shown(kRows);
    DiffPaint paint = banded(3, 3);
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 2), "#FF0000");
    EXPECT_EQ(shown.pixel(-3, 3), "#0000FF");
    EXPECT_EQ(shown.pixel(-3, 4), "#00FF00");
    paint.band_end = 4;
    diff_text_view_set_paint(shown.view(), &paint);
    diff_pixels::wait_drawn(shown.view());
    EXPECT_EQ(shown.pixel(-3, 2), "#FF0000");
    EXPECT_EQ(shown.pixel(-3, 3), "#000080");
    EXPECT_EQ(shown.pixel(-3, 4), "#00FF00");
    diff_text_view_set_paint(shown.view(), nullptr);
}

} // namespace
