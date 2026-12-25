// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the linked scrolling of two text views on a real display (the tests skip without one):
// by row up and down, by value sideways, the changes that are not moves, bounds, forget().

#include "ui/diff_scroll.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <memory>
#include <string>

#include "diff_pixels.h"
#include "ui/gtkx/signal.h"

namespace {

using diff_pixels::spin_until;
using vermilion::ui::DiffScroll;

bool g_display = false;

// `count` lines "row N " and `width` letters x; no newline after the last, so every row has text.
std::string rows(int count, int width) {
    std::string text;
    for (int n = 0; n < count; ++n) {
        text += (n > 0 ? "\n" : "") + std::string("row ") + std::to_string(n) + " " +
                std::string(static_cast<std::size_t>(width), 'x');
    }
    return text;
}

// Makes rows `first` to `end` (not included) of `view` 12 pixels higher than the others.
void make_higher(GtkTextView* view, int first, int end) {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(view);
    GtkTextTag* tag =
        gtk_text_buffer_create_tag(buffer, nullptr, "pixels-below-lines", 12, nullptr);
    GtkTextIter start;
    GtkTextIter stop;
    gtk_text_buffer_get_iter_at_line(buffer, &start, first);
    gtk_text_buffer_get_iter_at_line(buffer, &stop, end);
    gtk_text_buffer_apply_tag(buffer, tag, &start, &stop);
}

class DiffScrollTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }

    void TearDown() override {
        link_.reset(); // before the views it borrows
        if (window_ != nullptr) {
            gtk_window_destroy(GTK_WINDOW(window_));
        }
    }

    // Shows `left` and `right` side by side, each in a read-only text view without wrapping in a
    // scrolled window, in a window 400 by 300 pixels; makes rows 20 to 39 of the left view higher
    // when `higher`; links the views and waits until both texts are laid out.
    void open(const std::string& left, const std::string& right, bool higher = false) {
        window_ = gtk_window_new();
        gtk_window_set_default_size(GTK_WINDOW(window_), 400, 300);
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
        const std::string* texts[2] = {&left, &right};
        for (int side = 0; side < 2; ++side) {
            GtkWidget* view = gtk_text_view_new();
            view_[side] = GTK_TEXT_VIEW(view);
            gtk_text_view_set_editable(view_[side], FALSE);
            gtk_text_view_set_monospace(view_[side], TRUE);
            gtk_text_view_set_wrap_mode(view_[side], GTK_WRAP_NONE);
            gtk_text_buffer_set_text(gtk_text_view_get_buffer(view_[side]), texts[side]->c_str(),
                                     -1);
            GtkWidget* scrolled = gtk_scrolled_window_new();
            gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), view);
            gtk_widget_set_hexpand(scrolled, TRUE);
            gtk_widget_set_vexpand(scrolled, TRUE);
            gtk_box_append(GTK_BOX(row), scrolled);
        }
        if (higher) {
            make_higher(view_[0], 20, 40);
        }
        gtk_window_set_child(GTK_WINDOW(window_), row);
        link_ = std::make_unique<DiffScroll>(view_[0], view_[1]);
        gtk_window_present(GTK_WINDOW(window_));
        ASSERT_TRUE(diff_pixels::wait_drawn(row));
        ASSERT_TRUE(spin_until([this] { return laid_out(0) && laid_out(1); }));
    }

    // True when every row of view `side` has its height.
    bool laid_out(int side) {
        const int count = gtk_text_buffer_get_line_count(gtk_text_view_get_buffer(view_[side]));
        for (int row = 0; row < count; ++row) {
            if (height_of(side, row) <= 0) {
                return false;
            }
        }
        return true;
    }

    GtkAdjustment* down(int side) {
        return gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view_[side]));
    }
    GtkAdjustment* across(int side) {
        return gtk_scrollable_get_hadjustment(GTK_SCROLLABLE(view_[side]));
    }
    double value(GtkAdjustment* adjustment) { return gtk_adjustment_get_value(adjustment); }
    // The largest value of `adjustment`.
    double end(GtkAdjustment* adjustment) {
        return gtk_adjustment_get_upper(adjustment) - gtk_adjustment_get_page_size(adjustment);
    }

    // The top and the height of `row` in view `side`, in the coordinates of its vertical value.
    int top_of(int side, int row) {
        int top = 0;
        int height = 0;
        place(side, row, top, height);
        return top;
    }
    int height_of(int side, int row) {
        int top = 0;
        int height = 0;
        place(side, row, top, height);
        return height;
    }
    void place(int side, int row, int& top, int& height) {
        GtkTextIter line;
        gtk_text_buffer_get_iter_at_line(gtk_text_view_get_buffer(view_[side]), &line, row);
        gtk_text_view_get_line_yrange(view_[side], &line, &top, &height);
    }
    // The row at the top of view `side`.
    int top_row(int side) {
        GtkTextIter line;
        int top = 0;
        gtk_text_view_get_line_at_y(view_[side], &line, static_cast<int>(value(down(side))), &top);
        return gtk_text_iter_get_line(&line);
    }

    // Gives `adjustment` new bounds: from 0 to `upper`, its page size kept, its value kept within.
    void bounds(GtkAdjustment* adjustment, double upper) {
        const double page = gtk_adjustment_get_page_size(adjustment);
        gtk_adjustment_configure(adjustment, value(adjustment), 0.0, upper, page * 0.1, page * 0.9,
                                 page);
    }

    GtkWidget* window_ = nullptr;
    GtkTextView* view_[2] = {nullptr, nullptr};
    std::unique_ptr<DiffScroll> link_;
};

TEST_F(DiffScrollTest, UpAndDownTheOtherViewShowsTheSameTopRowBothWays) {
    open(rows(200, 30), rows(200, 30));
    EXPECT_EQ(value(down(1)), 0.0);
    gtk_adjustment_set_value(down(0), top_of(0, 60) + 5.0);
    EXPECT_EQ(top_row(1), 60);
    EXPECT_NEAR(value(down(1)), top_of(1, 60) + 5.0, 0.01);
    gtk_adjustment_set_value(down(1), top_of(1, 120));
    EXPECT_EQ(top_row(0), 120);
    EXPECT_NEAR(value(down(0)), top_of(0, 120), 0.01);
    EXPECT_EQ(value(across(0)), 0.0);
    EXPECT_EQ(value(across(1)), 0.0);
}

TEST_F(DiffScrollTest, WhereRowsDifferInHeightTheTopRowIsTheSameNotTheValue) {
    open(rows(200, 30), rows(200, 30), true);
    ASSERT_EQ(height_of(0, 20), height_of(1, 20) + 12);
    ASSERT_EQ(height_of(0, 40), height_of(1, 40));
    // Down from the left: row 100, half of it above the top.
    gtk_adjustment_set_value(down(0), top_of(0, 100) + height_of(0, 100) / 2.0);
    EXPECT_EQ(top_row(1), 100);
    EXPECT_NEAR(value(down(1)), top_of(1, 100) + height_of(1, 100) / 2.0, 0.01);
    EXPECT_NEAR(value(down(0)) - value(down(1)), 20 * 12, 0.01);
    // Up from the right: row 30, a higher row on the left, a quarter of it above the top.
    gtk_adjustment_set_value(down(1), top_of(1, 30) + height_of(1, 30) / 4.0);
    EXPECT_EQ(top_row(0), 30);
    EXPECT_NEAR(value(down(0)), top_of(0, 30) + height_of(0, 30) / 4.0, 0.01);
}

TEST_F(DiffScrollTest, SidewaysTheSameValueAndANarrowerViewStopsAtItsEnd) {
    open(rows(50, 300), rows(50, 60));
    ASSERT_GT(end(across(0)), 1000.0);
    ASSERT_LT(end(across(1)), 1000.0);
    ASSERT_GT(end(across(1)), 50.0);
    gtk_adjustment_set_value(across(0), 1000.0);
    EXPECT_EQ(value(across(1)), end(across(1)));
    EXPECT_EQ(value(across(0)), 1000.0); // the narrower view does not pull it back
    gtk_adjustment_set_value(across(1), 50.0);
    EXPECT_EQ(value(across(0)), 50.0);
    EXPECT_EQ(value(down(0)), 0.0);
    EXPECT_EQ(value(down(1)), 0.0);
}

TEST_F(DiffScrollTest, AChangeOfTheViewThatFollowsLessThanAPixelFromThePositionIsNotAMove) {
    open(rows(200, 300), rows(200, 300));
    gtk_adjustment_set_value(down(0), top_of(0, 60));
    const double left = value(down(0));
    gtk_adjustment_set_value(down(1), value(down(1)) + 0.5); // as GTK rounds an animated value
    EXPECT_EQ(value(down(0)), left);
    gtk_adjustment_set_value(down(1), value(down(1)) + 3.0);
    EXPECT_NEAR(value(down(0)), left + 3.5, 0.01);
    // Every change of the view that moved last is a move, however small.
    gtk_adjustment_set_value(down(1), value(down(1)) + 0.5);
    EXPECT_NEAR(value(down(0)), left + 4.0, 0.01);
    gtk_adjustment_set_value(across(0), 100.0);
    gtk_adjustment_set_value(across(1), 100.4);
    EXPECT_EQ(value(across(0)), 100.0);
    gtk_adjustment_set_value(across(0), 100.6);
    EXPECT_EQ(value(across(1)), 100.6);
    gtk_adjustment_set_value(across(1), 99.6);
    EXPECT_EQ(value(across(0)), 99.6);
}

TEST_F(DiffScrollTest, BoundsThatStopTheViewThatFollowsDoNotPullTheOtherBack) {
    open(rows(200, 300), rows(200, 60));
    gtk_adjustment_set_value(across(0), 1000.0);
    const double narrow = value(across(1));
    bounds(across(1), gtk_adjustment_get_upper(across(1)) - 100.0);
    EXPECT_EQ(value(across(1)), narrow - 100.0);
    EXPECT_EQ(value(across(0)), 1000.0);
    gtk_adjustment_set_value(down(0), top_of(0, 150));
    bounds(down(1), top_of(1, 100));
    EXPECT_LT(value(down(1)), top_of(1, 100));
    EXPECT_EQ(value(down(0)), top_of(0, 150));
}

TEST_F(DiffScrollTest, BoundsThatStopTheViewThatMovedMoveTheOtherWithIt) {
    open(rows(200, 300), rows(200, 300));
    gtk_adjustment_set_value(down(0), top_of(0, 150));
    gtk_adjustment_set_value(across(0), 1000.0);
    bounds(down(0), top_of(0, 100));
    bounds(across(0), 800.0);
    EXPECT_LT(value(down(0)), top_of(0, 100));
    EXPECT_EQ(top_row(1), top_row(0));
    EXPECT_NEAR(value(down(1)), value(down(0)), 0.01);
    EXPECT_EQ(value(across(1)), value(across(0)));
}

TEST_F(DiffScrollTest, TheViewThatFollowsIsSetToThePositionAgainWhenItsBoundsGrow) {
    open(rows(200, 300), rows(200, 60));
    gtk_adjustment_set_value(across(0), 1000.0);
    const double upper = gtk_adjustment_get_upper(across(1));
    bounds(across(1), upper - 100.0);
    bounds(across(1), upper + 2000.0);
    EXPECT_EQ(value(across(1)), 1000.0);
    const double tall = gtk_adjustment_get_upper(down(1));
    gtk_adjustment_set_value(down(0), top_of(0, 150));
    bounds(down(1), top_of(1, 100));
    bounds(down(1), tall);
    EXPECT_EQ(value(down(1)), top_of(1, 150));
}

TEST_F(DiffScrollTest, AValueAViewChangesWhileTheLinkSetsItIsNotPassedBack) {
    open(rows(200, 30), rows(200, 30));
    // As GTK's text view may move the value it was just given, the right view adds 5 pixels, once.
    bool armed = true;
    vermilion::gtkx::SignalConnection nudge = vermilion::gtkx::connect<void(GtkAdjustment*)>(
        down(1), "value-changed", [&armed](GtkAdjustment* adjustment) {
            if (armed) {
                armed = false;
                gtk_adjustment_set_value(adjustment, gtk_adjustment_get_value(adjustment) + 5.0);
            }
        });
    gtk_adjustment_set_value(down(0), top_of(0, 60));
    EXPECT_FALSE(armed);
    EXPECT_EQ(value(down(0)), top_of(0, 60));
    EXPECT_EQ(value(down(1)), top_of(1, 60) + 5.0);
}

TEST_F(DiffScrollTest, AfterForgetNewBoundsSetNothingUntilTheNextMove) {
    open(rows(200, 300), rows(200, 60));
    gtk_adjustment_set_value(across(0), 1000.0);
    gtk_adjustment_set_value(down(0), top_of(0, 150));
    const double upper = gtk_adjustment_get_upper(across(1));
    const double tall = gtk_adjustment_get_upper(down(1));
    bounds(across(1), upper - 100.0);
    bounds(down(1), top_of(1, 100));
    link_->forget();
    bounds(across(1), upper + 2000.0);
    bounds(down(1), tall);
    EXPECT_LT(value(across(1)), 1000.0);
    EXPECT_LT(value(down(1)), top_of(1, 100));
    EXPECT_EQ(value(across(0)), 1000.0);
    EXPECT_EQ(value(down(0)), top_of(0, 150));
    // The next move is any change, even one less than a pixel from the position forgotten.
    gtk_adjustment_set_value(down(0), top_of(0, 150) + 0.5);
    EXPECT_NEAR(value(down(1)), top_of(1, 150) + 0.5, 0.01);
    gtk_adjustment_set_value(across(1), value(across(1)) + 10.0);
    EXPECT_EQ(value(across(0)), value(across(1)));
}

TEST_F(DiffScrollTest, AScrollThatGtkAnimatesEndsInBothViews) {
    open(rows(200, 300), rows(200, 300), true);
    // Both views scroll to row 150, a quarter of the way down and to the line start, as the diff
    // panes do; GTK animates each scroll.
    for (GtkTextView* view : view_) {
        GtkTextIter line;
        gtk_text_buffer_get_iter_at_line(gtk_text_view_get_buffer(view), &line, 150);
        gtk_text_view_scroll_to_iter(view, &line, 0.0, TRUE, 0.0, 0.25);
    }
    const int quarter = static_cast<int>(gtk_adjustment_get_page_size(down(0)) / 4.0);
    EXPECT_TRUE(spin_until([&] {
        const int left = top_of(0, 150) - static_cast<int>(value(down(0)));
        const int right = top_of(1, 150) - static_cast<int>(value(down(1)));
        return top_row(0) == top_row(1) && left > quarter - 30 && left < quarter + 30 &&
               right > quarter - 30 && right < quarter + 30;
    }));
}

TEST_F(DiffScrollTest, AViewOffTheScreenNeitherMovesNorFollows) {
    open(rows(200, 300), rows(200, 300));
    gtk_widget_set_visible(window_, FALSE); // the views are unmapped
    ASSERT_FALSE(gtk_widget_get_mapped(GTK_WIDGET(view_[0])));
    gtk_adjustment_set_value(down(0), top_of(0, 60));
    gtk_adjustment_set_value(across(1), 100.0);
    EXPECT_EQ(value(down(0)), top_of(0, 60));
    EXPECT_EQ(value(down(1)), 0.0);
    EXPECT_EQ(value(across(0)), 0.0);
}

// Counts a critical message in `data` (an int).
void count_critical(const gchar*, GLogLevelFlags, const gchar*, gpointer data) {
    ++*static_cast<int*>(data);
}

TEST_F(DiffScrollTest, ClosingTheWindowWhileGtkAnimatesAScrollLogsNothing) {
    open(rows(200, 30), rows(200, 30));
    int criticals = 0;
    const guint gobject =
        g_log_set_handler("GLib-GObject", G_LOG_LEVEL_CRITICAL, count_critical, &criticals);
    const guint gdk = g_log_set_handler("Gdk", G_LOG_LEVEL_CRITICAL, count_critical, &criticals);
    // The left view scrolls to row 150 (GTK animates it) and the rows there become higher; then
    // the window closes. GTK ends the animation as it takes the view off the screen, and a value
    // that the link set from inside that would make GLib and GDK log two critical messages.
    GtkTextIter line;
    gtk_text_buffer_get_iter_at_line(gtk_text_view_get_buffer(view_[0]), &line, 150);
    gtk_text_view_scroll_to_iter(view_[0], &line, 0.0, TRUE, 0.0, 0.25);
    ASSERT_TRUE(spin_until([this] { return value(down(0)) > 0.0; }));
    make_higher(view_[0], 140, 170);
    gtk_window_destroy(GTK_WINDOW(window_));
    window_ = nullptr;
    g_log_remove_handler("GLib-GObject", gobject);
    g_log_remove_handler("Gdk", gdk);
    EXPECT_EQ(criticals, 0);
}

TEST_F(DiffScrollTest, WithoutTheLinkTheViewsScrollAlone) {
    open(rows(200, 300), rows(200, 300));
    link_.reset();
    gtk_adjustment_set_value(down(0), top_of(0, 60));
    gtk_adjustment_set_value(across(1), 100.0);
    EXPECT_EQ(value(down(1)), 0.0);
    EXPECT_EQ(value(across(0)), 0.0);
}

} // namespace
