// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for typewriter mode: the cursor's line is in the middle of the view after every move that
// the keyboard or a command makes, and nothing moves for the mouse. On a real display.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cmath>
#include <functional>
#include <memory>
#include <string>

#include "ui/typewriter_scroll.h"

namespace {

using vermilion::ui::TypewriterScroll;

bool g_display = false;

bool pump_until(const std::function<bool()>& done) {
    const gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(500);
    }
    return done();
}

class TypewriterTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = gtk_window_new(); // toplevel; destroyed in TearDown
        gtk_window_set_default_size(GTK_WINDOW(window_), 600, 401);
        GtkWidget* scrolled = gtk_scrolled_window_new();
        view_ = GTK_TEXT_VIEW(gtk_text_view_new());
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), GTK_WIDGET(view_));
        gtk_window_set_child(GTK_WINDOW(window_), scrolled);
        scroll_ = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view_));
        typewriter_ = std::make_unique<TypewriterScroll>(view_);
    }

    void TearDown() override {
        typewriter_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(GTK_WINDOW(window_));
        }
    }

    GtkTextBuffer* buffer() const { return gtk_text_view_get_buffer(view_); }

    void lines(int count) {
        std::string text;
        for (int i = 1; i < count; ++i) {
            text += "line " + std::to_string(i) + "\n";
        }
        text += "line " + std::to_string(count);
        gtk_text_buffer_set_text(buffer(), text.c_str(), -1);
        go_to(0);
    }

    void show() {
        gtk_window_present(GTK_WINDOW(window_));
        ASSERT_TRUE(pump_until([this] { return gtk_adjustment_get_page_size(scroll_) > 100; }));
        settle();
    }

    // Until nothing has moved for ten frames' time and many turns of the main loop: on a busy
    // computer the time alone passes with nothing done.
    void settle() {
        double value = -1;
        gint64 since = g_get_monotonic_time();
        int turns = 0;
        pump_until([&] {
            const double now = gtk_adjustment_get_value(scroll_);
            ++turns;
            if (now != value) {
                value = now;
                since = g_get_monotonic_time();
                turns = 0;
            }
            return g_get_monotonic_time() - since > 160000 && turns > 150;
        });
    }

    void go_to(int line) {
        GtkTextIter place;
        gtk_text_buffer_get_iter_at_line(buffer(), &place, line);
        gtk_text_buffer_place_cursor(buffer(), &place);
    }

    // How far the middle of the cursor's line is below the middle of the view, in pixels.
    double off_centre() const {
        GtkTextIter cursor;
        gtk_text_buffer_get_iter_at_mark(buffer(), &cursor, gtk_text_buffer_get_insert(buffer()));
        GdkRectangle line;
        gtk_text_view_get_iter_location(view_, &cursor, &line);
        return line.y + line.height / 2.0 - gtk_adjustment_get_value(scroll_) -
               gtk_adjustment_get_page_size(scroll_) / 2.0;
    }

    double value() const { return gtk_adjustment_get_value(scroll_); }

    GtkWidget* window_ = nullptr;
    GtkTextView* view_ = nullptr;     // borrowed; the window owns it
    GtkAdjustment* scroll_ = nullptr; // borrowed
    std::unique_ptr<TypewriterScroll> typewriter_;
};

TEST_F(TypewriterTest, OffItChangesNothing) {
    lines(300);
    show();
    go_to(150);
    settle();
    EXPECT_EQ(value(), 0.0);
    EXPECT_EQ(gtk_text_view_get_bottom_margin(view_), 0);
}

TEST_F(TypewriterTest, TheTextStartsAtTheTop) {
    lines(300);
    typewriter_->set(true, false);
    show();
    EXPECT_EQ(value(), 0.0);
    go_to(3);
    settle();
    EXPECT_EQ(value(), 0.0);
    EXPECT_LT(off_centre(), 0.0);
}

TEST_F(TypewriterTest, EveryMoveCentresTheLine) {
    lines(300);
    typewriter_->set(true, false);
    show();
    for (const int line : {150, 151, 40, 290, 120}) {
        go_to(line);
        settle();
        EXPECT_NEAR(off_centre(), 0.0, 1.0) << "line " << line;
    }
}

// GTK draws after the queued scroll has run, so what is on the screen never shows another place.
TEST_F(TypewriterTest, TheLineIsCentredBeforeTheNextDrawing) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    settle();
    go_to(151);
    bool drawn = false;
    g_signal_connect_swapped(gtk_widget_get_frame_clock(window_), "before-paint",
                             G_CALLBACK(+[](bool* seen) { *seen = true; }), &drawn);
    while (!drawn && std::abs(off_centre()) > 1.0) {
        g_main_context_iteration(nullptr, TRUE);
    }
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
    g_signal_handlers_disconnect_by_data(gtk_widget_get_frame_clock(window_), &drawn);
}

TEST_F(TypewriterTest, TheLastLineIsCentredToo) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(299);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, NewLinesAtTheEndStayInTheMiddle) {
    lines(60);
    typewriter_->set(true, false);
    show();
    go_to(59);
    settle();
    for (int i = 0; i < 20; ++i) {
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(buffer(), &end);
        gtk_text_buffer_place_cursor(buffer(), &end);
        gtk_text_buffer_insert_at_cursor(buffer(), "\nmore", -1);
        settle();
        ASSERT_NEAR(off_centre(), 0.0, 1.0) << "after " << i + 1 << " lines";
    }
}

TEST_F(TypewriterTest, AShortTextIsNotMoved) {
    lines(3);
    typewriter_->set(true, false);
    show();
    go_to(2);
    settle();
    EXPECT_EQ(value(), 0.0);
}

TEST_F(TypewriterTest, TheRowOfAWrappedLineIsCentred) {
    std::string text;
    for (int i = 0; i < 4000; ++i) {
        text += "word" + std::to_string(i) + " ";
    }
    gtk_text_view_set_wrap_mode(view_, GTK_WRAP_WORD_CHAR);
    gtk_text_buffer_set_text(buffer(), text.c_str(), -1);
    typewriter_->set(true, false);
    show();
    GtkTextIter place;
    gtk_text_buffer_get_iter_at_offset(buffer(), &place, static_cast<int>(text.size()) / 2);
    gtk_text_buffer_place_cursor(buffer(), &place);
    settle();
    EXPECT_GT(value(), 0.0);
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, APressOfTheMouseMovesNothing) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    settle();
    const double before = value();
    typewriter_->pointer_pressed();
    go_to(155);
    settle();
    EXPECT_EQ(value(), before);
    typewriter_->pointer_released();
    settle();
    EXPECT_EQ(value(), before);
    go_to(156); // the next key
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, WithTheSecondBoxAClickCentresWhenTheButtonIsLetGo) {
    lines(300);
    typewriter_->set(true, true);
    show();
    go_to(150);
    settle();
    const double before = value();
    typewriter_->pointer_pressed();
    go_to(152);
    go_to(155); // drawn along while the button is down
    settle();
    EXPECT_EQ(value(), before);
    typewriter_->pointer_released();
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

// The end of a press can be lost, as after a drag that dropped text: a key ends it.
TEST_F(TypewriterTest, AKeyEndsAPressWhoseEndWasLost) {
    lines(300);
    typewriter_->set(true, false);
    show();
    typewriter_->pointer_pressed();
    typewriter_->key_pressed();
    go_to(150);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, TheWheelScrollsUntilTheCursorMoves) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    settle();
    gtk_adjustment_set_value(scroll_, 40.0);
    settle();
    EXPECT_EQ(value(), 40.0);
    go_to(151);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, TheSpaceBelowFollowsTheHeightOfTheView) {
    lines(300);
    typewriter_->set(true, false);
    show();
    const int space = gtk_text_view_get_bottom_margin(view_);
    EXPECT_GT(space, 100);
    gtk_window_set_default_size(GTK_WINDOW(window_), 600, 700);
    EXPECT_TRUE(
        pump_until([this, space] { return gtk_text_view_get_bottom_margin(view_) > space + 50; }));
    go_to(299);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

// The lines of a paste have no heights yet when the cursor stands below them: the scroll waits for
// them, and does not end above the cursor.
TEST_F(TypewriterTest, APasteOfAnyLengthEndsInTheMiddle) {
    lines(100);
    typewriter_->set(true, false);
    show();
    for (const int count : {1, 3, 20, 60, 2000}) {
        go_to(50);
        settle();
        std::string pasted;
        for (int i = 0; i < count; ++i) {
            pasted += "pasted\n";
        }
        gtk_text_buffer_begin_user_action(buffer());
        gtk_text_buffer_insert_at_cursor(buffer(), pasted.c_str(), -1);
        gtk_text_buffer_end_user_action(buffer());
        settle();
        EXPECT_NEAR(off_centre(), 0.0, 1.0) << count << " lines";
        gtk_text_buffer_undo(buffer());
        settle();
        EXPECT_NEAR(off_centre(), 0.0, 1.0) << count << " lines, undone";
        gtk_text_buffer_redo(buffer());
        settle();
        EXPECT_NEAR(off_centre(), 0.0, 1.0) << count << " lines, done again";
        gtk_text_buffer_undo(buffer());
        settle();
    }
}

// Page Down on the last line has nowhere to go but into the space below it.
TEST_F(TypewriterTest, PageUpMovesAtOnceAfterPagesDownAtTheEnd) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(299);
    settle();
    const auto page = [this](int count) {
        g_signal_emit_by_name(view_, "move-cursor", GTK_MOVEMENT_PAGES, count, FALSE);
        settle();
    };
    const auto line = [this] {
        GtkTextIter cursor;
        gtk_text_buffer_get_iter_at_mark(buffer(), &cursor, gtk_text_buffer_get_insert(buffer()));
        return gtk_text_iter_get_line(&cursor);
    };
    for (int i = 0; i < 4; ++i) {
        page(1);
        EXPECT_EQ(line(), 299);
        EXPECT_NEAR(off_centre(), 0.0, 1.0);
    }
    page(-1);
    EXPECT_LT(line(), 290);
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, AnotherFontOrWrapKeepsTheLineInTheMiddle) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    settle();
    GtkCssProvider* font = gtk_css_provider_new(); // full reference
    gtk_style_context_add_provider_for_display(gtk_widget_get_display(window_),
                                               GTK_STYLE_PROVIDER(font),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    gtk_css_provider_load_from_string(font, "textview { font-size: 24px; }");
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0) << "a larger font";
    gtk_css_provider_load_from_string(font, "textview { font-size: 9px; }");
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0) << "a smaller font";
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(buffer(), &start);
    gtk_text_buffer_insert(buffer(), &start, (std::string(3000, 'w') + " x\n").c_str(), -1);
    gtk_text_view_set_wrap_mode(view_, GTK_WRAP_CHAR);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0) << "wrapped";
    gtk_style_context_remove_provider_for_display(gtk_widget_get_display(window_),
                                                  GTK_STYLE_PROVIDER(font));
    g_object_unref(font);
}

// The menu's handler puts the cursor where the pointer is, and the menu keeps the button's release
// for itself.
TEST_F(TypewriterTest, TheRightClickMenuMovesNothingAndHoldsNothingUp) {
    lines(300);
    typewriter_->set(true, true);
    show();
    go_to(150);
    settle();
    const double before = value();
    typewriter_->menu_opened();
    go_to(156);
    settle();
    EXPECT_NEAR(value(), before, 1.0);
    go_to(157); // F3, which the text view never hears of
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, APointerThatMovesWithNoButtonDownEndsALostPress) {
    lines(300);
    typewriter_->set(true, false);
    show();
    typewriter_->pointer_pressed();
    typewriter_->pointer_moved(true);
    go_to(150);
    settle();
    EXPECT_NEAR(value(), 0.0, 1.0);
    typewriter_->pointer_moved(false);
    go_to(151);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

// A cursor that is put back after a reload has not been moved by anybody.
TEST_F(TypewriterTest, LetGoTakesBackACentringThatIsNotDoneYet) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    EXPECT_TRUE(typewriter_->holds());
    typewriter_->let_go();
    EXPECT_FALSE(typewriter_->holds());
    gtk_adjustment_set_value(scroll_, 40.0);
    settle();
    EXPECT_NEAR(value(), 40.0, 1.0);
    go_to(151);
    settle();
    EXPECT_TRUE(typewriter_->holds());
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

// GTK lays the whole text out again when the space changes, so a pixel more of the window does not
// change it.
TEST_F(TypewriterTest, TheSpaceBelowGrowsInLargeSteps) {
    lines(300);
    typewriter_->set(true, false);
    show();
    const int space = gtk_text_view_get_bottom_margin(view_);
    EXPECT_EQ(space % TypewriterScroll::kSpaceStep, 0);
    int changes = 0;
    g_signal_connect_swapped(view_, "notify::bottom-margin",
                             G_CALLBACK(+[](int* count) { ++*count; }), &changes);
    const double page = gtk_adjustment_get_page_size(scroll_);
    for (int height = 402; height < 440; height += 6) {
        gtk_window_set_default_size(GTK_WINDOW(window_), 600, height);
        settle();
    }
    EXPECT_GT(gtk_adjustment_get_page_size(scroll_), page + 20);
    EXPECT_EQ(changes, 0);
    EXPECT_EQ(gtk_text_view_get_bottom_margin(view_), space);
    g_signal_handlers_disconnect_by_data(view_, &changes);
}

TEST_F(TypewriterTest, TheLineStaysInTheMiddleOfAWindowThatGrows) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    settle();
    const double page = gtk_adjustment_get_page_size(scroll_);
    gtk_window_set_default_size(GTK_WINDOW(window_), 600, 700);
    ASSERT_TRUE(
        pump_until([this, page] { return gtk_adjustment_get_page_size(scroll_) > page + 200; }));
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, AWindowThatGrowsKeepsWhatTheWheelShows) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    settle();
    typewriter_->wheel_turned();
    gtk_adjustment_set_value(scroll_, 40.0);
    const double page = gtk_adjustment_get_page_size(scroll_);
    gtk_window_set_default_size(GTK_WINDOW(window_), 600, 700);
    ASSERT_TRUE(
        pump_until([this, page] { return gtk_adjustment_get_page_size(scroll_) > page + 200; }));
    settle();
    EXPECT_NEAR(value(), 40.0, 1.0);
}

// Most lines of a long text have no height yet when it is shown. A scroll to a place among them
// showed the wrong ones, whose heights then pushed it on, through every line up to the cursor: two
// seconds for this jump in a text of 200,000 lines.
TEST_F(TypewriterTest, AJumpInALongTextIsOneScroll) {
    lines(100000);
    typewriter_->set(true, false);
    show();
    int changes = 0;
    g_signal_connect_swapped(scroll_, "changed", G_CALLBACK(+[](int* count) { ++*count; }),
                             &changes);
    go_to(60000);
    for (int i = 0; i < 40; ++i) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    EXPECT_LT(changes, 200);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
    g_signal_handlers_disconnect_by_data(scroll_, &changes);
}

// Paragraphs that are many rows high, and not laid out yet, stand above the cursor's.
TEST_F(TypewriterTest, LongParagraphsDoNotPushTheLineAway) {
    std::string text;
    for (int i = 0; i < 40; ++i) {
        for (int word = 0; word < 1500; ++word) {
            text += "word" + std::to_string(word) + " ";
        }
        text += "\n\n";
    }
    gtk_text_view_set_wrap_mode(view_, GTK_WRAP_WORD_CHAR);
    gtk_text_buffer_set_text(buffer(), text.c_str(), -1);
    typewriter_->set(true, false);
    show();
    GtkTextIter place;
    gtk_text_buffer_get_iter_at_offset(buffer(), &place, static_cast<int>(text.size()) / 2);
    gtk_text_buffer_place_cursor(buffer(), &place);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
    for (int i = 0; i < 20; ++i) {
        gtk_text_buffer_insert_at_cursor(buffer(), i % 5 == 4 ? "\n" : "x", -1);
        settle();
        ASSERT_NEAR(off_centre(), 0.0, 1.0) << "after " << i + 1 << " keys";
    }
}

TEST_F(TypewriterTest, TurnedOnItCentresAndTurnedOffItTakesTheSpaceAway) {
    lines(300);
    show();
    go_to(150);
    settle();
    typewriter_->set(true, false);
    settle();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
    typewriter_->set(false, false);
    settle();
    EXPECT_EQ(gtk_text_view_get_bottom_margin(view_), 0);
    const double before = value();
    go_to(160);
    settle();
    EXPECT_EQ(value(), before);
}

// The cursor moves while the view is not on the screen: its first drawing shows the right place.
TEST_F(TypewriterTest, AViewThatIsShownLaterShowsTheLineInTheMiddle) {
    lines(300);
    typewriter_->set(true, false);
    go_to(150);
    settle();
    show();
    EXPECT_NEAR(off_centre(), 0.0, 1.0);
}

TEST_F(TypewriterTest, ItCanGoWhileAScrollIsQueued) {
    lines(300);
    typewriter_->set(true, false);
    show();
    go_to(150);
    typewriter_.reset();
    settle();
    EXPECT_EQ(value(), 0.0);
}

} // namespace
