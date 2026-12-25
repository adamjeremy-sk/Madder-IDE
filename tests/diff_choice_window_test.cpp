// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the choices in the diff window on a real display (the tests skip without one): the
// buttons of the bar and of the gutter, their keys, what a choice shows next, and the note that a
// side has changed. The document is a text of the test's own.

#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/diff_choice.h"
#include "core/diff_messages.h"
#include "core/text_lines.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_app.h"
#include "test_resource.h"
#include "ui/diff_choice_renderer.h"
#include "ui/diff_launcher.h"

namespace {

using diff_pane_harness::buffer_of;
using diff_pane_harness::text_of;
using diff_pixels::spin_until;
using vermilion::DiffChoice;
using vermilion::DiffPlace;
using vermilion::DiffRequest;
using vermilion::ui::diff_choice_renderer_has;
using vermilion::ui::diff_choice_renderer_on;
using vermilion::ui::DiffLauncher;

bool g_display = false;

class DiffChoiceWindowTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        parent_ = GTK_WINDOW(gtk_window_new()); // destroyed in TearDown
        launcher_ = make_launcher();
    }

    static std::unique_ptr<DiffLauncher> make_launcher() {
        static GtkApplication* const app =
            test_app::registered("io.github.adamjeremy_sk.VermilionDiffChoiceTest");
        return std::make_unique<DiffLauncher>(app, [] { return std::string("10:00:00"); });
    }

    void TearDown() override {
        launcher_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // The window over file_ and text_, a document of the test's.
    void open(bool document = true) {
        DiffLauncher::Request request;
        request.parent = parent_;
        request.left_label = "On disk: a.txt";
        request.right_label = "In the editor: a.txt";
        request.take = [this]() -> std::optional<DiffRequest> {
            ++takes_;
            DiffRequest sides;
            sides.left.text = *file_;
            sides.left.name = std::string(vermilion::kDiskName);
            sides.left.place = std::string(vermilion::kDiskPlace);
            sides.right.text = text_;
            sides.right.name = std::string(vermilion::kEditorName);
            sides.right.place = std::string(vermilion::kEditorPlace);
            sides.places = places_;
            sides.places_of = file_;
            return sides;
        };
        if (document) {
            request.target.can_change = [this] { return can_change_; };
            request.target.choose = [this](const DiffLauncher::Made& made) {
                if (late_) {
                    return false;
                }
                before_.push_back({text_, places_});
                if (made.edit) {
                    const auto starts = vermilion::line_starts(text_);
                    const std::size_t begin = starts[made.edit->begin];
                    text_.replace(begin, starts[made.edit->end] - begin, made.edit->text);
                }
                if (made.change.place != vermilion::kNoPlace) {
                    places_.erase(places_.begin() + static_cast<std::ptrdiff_t>(made.change.place));
                }
                return true;
            };
            request.target.take_back = [this] {
                if (before_.empty()) {
                    return false;
                }
                text_ = before_.back().text;
                places_ = before_.back().places;
                before_.pop_back();
                return true;
            };
        }
        request.watch = [this](std::function<void(const std::string&)> changed) {
            changed_ = std::move(changed);
            return std::make_shared<int>(0);
        };
        launcher_->compare(std::move(request));
        ASSERT_TRUE(settle());
    }

    bool settle() {
        return spin_until([this] { return !launcher_->busy(); });
    }

    vermilion::ui::DiffView& view() { return launcher_->window()->view(); }

    void press(const char* action) {
        ASSERT_TRUE(
            gtk_widget_activate_action(GTK_WIDGET(launcher_->window()->window()), action, nullptr));
        ASSERT_TRUE(settle());
    }

    bool enabled(const char* name) {
        return g_action_group_get_action_enabled(G_ACTION_GROUP(launcher_->window()->window()),
                                                 name) != FALSE;
    }

    // The labels of the buttons that the bar shows, without the letter's underline.
    std::string bar() {
        std::string labels;
        GtkWidget* row = // borrowed
            gtk_widget_get_first_child(gtk_window_get_child(launcher_->window()->window()));
        for (GtkWidget* button = gtk_widget_get_first_child(row); button != nullptr;
             button = gtk_widget_get_next_sibling(button)) {
            if (gtk_widget_get_visible(button) != FALSE) {
                labels += labels.empty() ? "" : ", ";
                labels += gtk_button_get_label(GTK_BUTTON(button));
            }
        }
        return labels;
    }

    GtkWidget* column(DiffChoice choice) { return view().right().gutter().column(choice); }

    // A click on the gutter's button at `row`.
    void click(DiffChoice choice, int row) {
        GtkTextIter at;
        gtk_text_buffer_get_iter_at_line(buffer_of(view().right()), &at, row);
        GdkRectangle area{};
        gboolean takes = FALSE;
        takes = gtk_source_gutter_renderer_query_activatable(
            GTK_SOURCE_GUTTER_RENDERER(column(choice)), &at, &area);
        ASSERT_TRUE(takes);
        gtk_source_gutter_renderer_activate(GTK_SOURCE_GUTTER_RENDERER(column(choice)), &at, &area,
                                            1, static_cast<GdkModifierType>(0), 1);
        ASSERT_TRUE(settle());
    }

    struct Step {
        std::string text;
        std::vector<DiffPlace> places;
    };

    GtkWindow* parent_ = nullptr;
    std::unique_ptr<DiffLauncher> launcher_;
    std::shared_ptr<const std::string> file_ =
        std::make_shared<const std::string>("1\ntheirs\n3\n4\ntheirs too\n6\nfile only\n");
    std::string text_ = "1\nmine\n3\n4\nmine too\n6\n";
    std::vector<DiffPlace> places_;
    std::vector<Step> before_;
    std::function<void(const std::string&)> changed_;
    bool can_change_ = true;
    bool late_ = false;
    int takes_ = 0;
};

TEST_F(DiffChoiceWindowTest, WithoutADocumentThereAreNone) {
    open(false);
    EXPECT_EQ(bar(), "Previous Change, Next Change, Refresh, Show All, Find");
    EXPECT_FALSE(enabled("use-left"));
    EXPECT_FALSE(gtk_widget_get_visible(column(DiffChoice::UseLeft)));
}

TEST_F(DiffChoiceWindowTest, KeepMineIsThereWhileAPlaceIsOpen) {
    open();
    EXPECT_EQ(bar(), "Previous Change, Next Change, Use _Left, Use _Both, Refresh, Show All, Find");
    EXPECT_FALSE(gtk_widget_get_visible(column(DiffChoice::KeepMine)));
    places_ = {{1, 2, 1, 2}};
    press("win.refresh");
    EXPECT_EQ(bar(), "Previous Change, Next Change, Use _Left, Use _Both, _Keep Mine, Refresh, "
                     "Show All, Find");
    EXPECT_TRUE(gtk_widget_get_visible(column(DiffChoice::KeepMine)));
    EXPECT_TRUE(diff_choice_renderer_has(column(DiffChoice::KeepMine), 1));
    EXPECT_FALSE(diff_choice_renderer_has(column(DiffChoice::KeepMine), 4));
}

// Use Both needs lines on both sides: it is greyed where one has none.
TEST_F(DiffChoiceWindowTest, TheButtonsFollowTheCurrentChange) {
    open();
    ASSERT_EQ(view().change_count(), 3u);
    EXPECT_TRUE(enabled("use-left"));
    EXPECT_TRUE(enabled("use-both"));
    press("win.previous-change"); // the last one, with lines on the left only
    EXPECT_EQ(view().current_change(), 2u);
    EXPECT_TRUE(enabled("use-left"));
    EXPECT_FALSE(enabled("use-both"));
    EXPECT_TRUE(diff_choice_renderer_has(column(DiffChoice::UseLeft), 6));
    EXPECT_FALSE(diff_choice_renderer_has(column(DiffChoice::UseBoth), 6));
}

TEST_F(DiffChoiceWindowTest, AChoiceGoesIntoTheTextAndOnToTheNextChange) {
    open();
    press("win.use-both");
    EXPECT_EQ(text_, "1\nmine\ntheirs\n3\n4\nmine too\n6\n");
    EXPECT_EQ(takes_, 2);
    EXPECT_EQ(text_of(buffer_of(view().right())), "1\nmine\ntheirs\n3\n4\nmine too\n6\n");
    ASSERT_EQ(view().change_count(), 3u); // his own line is a change still
    EXPECT_EQ(view().current_change(), 1u);
    EXPECT_EQ(view().message(), "Change 2 of 3: line 5 on disk, line 6 in the editor");
    press("win.use-left");
    press("win.use-left");
    EXPECT_EQ(text_, "1\nmine\ntheirs\n3\n4\ntheirs too\n6\nfile only\n");
    EXPECT_EQ(view().current_change(), 0u); // nothing below: from the top again
    press("win.use-left");
    EXPECT_EQ(text_, *file_);
    EXPECT_EQ(view().change_count(), 0u);
    EXPECT_FALSE(enabled("use-left"));
    EXPECT_NE(view().message().find("identical"), std::string::npos) << view().message();
}

TEST_F(DiffChoiceWindowTest, TheGutterButtonOfAnyChangeWorks) {
    open();
    click(DiffChoice::UseLeft, 4);
    EXPECT_EQ(text_, "1\nmine\n3\n4\ntheirs too\n6\n");
    EXPECT_EQ(view().current_change(), 1u); // the one after it
    EXPECT_FALSE(diff_choice_renderer_has(column(DiffChoice::UseLeft), 4));
}

TEST_F(DiffChoiceWindowTest, NextAndPreviousGoToTheOpenPlacesFirst) {
    places_ = {{4, 5, 4, 5}};
    open();
    EXPECT_EQ(view().current_change(), 1u);
    EXPECT_EQ(view().message(), "Undecided 1 of 1: line 5 on disk, line 5 in the editor");
    press("win.next-change");
    EXPECT_EQ(view().current_change(), 1u);
    press("win.keep-mine");
    EXPECT_EQ(text_, "1\nmine\n3\n4\nmine too\n6\n");
    EXPECT_EQ(view().message(), vermilion::ui::kDiffAllDecidedMessage);
    EXPECT_EQ(bar(), "Previous Change, Next Change, Use _Left, Use _Both, Refresh, Show All, Find");
    ASSERT_EQ(view().change_count(), 3u);
    const std::size_t at = view().current_change();
    press("win.next-change"); // through all of them now
    EXPECT_NE(view().current_change(), at);
}

TEST_F(DiffChoiceWindowTest, ControlZTakesTheLatestChoiceBack) {
    places_ = {{1, 2, 1, 2}};
    open();
    press("win.use-left");
    ASSERT_TRUE(places_.empty());
    press("win.take-back");
    EXPECT_EQ(text_, "1\nmine\n3\n4\nmine too\n6\n");
    EXPECT_EQ(view().message(), vermilion::ui::kDiffTakenBackMessage);
    EXPECT_EQ(view().current_change(), 0u);
    EXPECT_NE(bar().find("_Keep Mine"), std::string::npos);
    const int takes = takes_;
    press("win.take-back");
    EXPECT_EQ(view().message(), vermilion::ui::kDiffNothingToTakeBackMessage);
    EXPECT_EQ(takes_, takes); // nothing is compared again
}

TEST_F(DiffChoiceWindowTest, AChoiceThatComesTooLateComparesAgainAndSaysSo) {
    open();
    late_ = true;
    const std::string before = text_;
    press("win.use-left");
    EXPECT_EQ(text_, before);
    EXPECT_EQ(view().message(), vermilion::ui::kDiffChoiceLateMessage);
    EXPECT_EQ(takes_, 2);
}

// At once, not after the quarter of a second that GTK shows a button pressed.
TEST_F(DiffChoiceWindowTest, TheLetterOfAButtonActsAtOnce) {
    open();
    GtkWidget* row = // borrowed
        gtk_widget_get_first_child(gtk_window_get_child(launcher_->window()->window()));
    GtkWidget* button = gtk_widget_get_first_child(row);
    while (g_strcmp0(gtk_button_get_label(GTK_BUTTON(button)), "Use _Left") != 0) {
        button = gtk_widget_get_next_sibling(button);
    }
    EXPECT_TRUE(gtk_widget_mnemonic_activate(button, FALSE));
    EXPECT_EQ(text_, "1\ntheirs\n3\n4\nmine too\n6\n");
    ASSERT_TRUE(settle());
    EXPECT_EQ(before_.size(), 1u);
}

TEST_F(DiffChoiceWindowTest, ATextThatCannotChangeHasItsButtonsGreyed) {
    can_change_ = false;
    open();
    EXPECT_NE(bar().find("Use _Left"), std::string::npos);
    EXPECT_FALSE(enabled("use-left"));
    EXPECT_FALSE(diff_choice_renderer_on(column(DiffChoice::UseLeft)));
    view().choose(DiffChoice::UseLeft);
    EXPECT_TRUE(before_.empty());
}

TEST_F(DiffChoiceWindowTest, ANoteTellsOfASideThatHasChanged) {
    open();
    EXPECT_EQ(view().note(), "");
    changed_(vermilion::changed_note(vermilion::kDiskName));
    EXPECT_EQ(view().note(), "The file on disk has changed since this comparison. Refresh (F5) "
                             "compares again.");
    press("win.refresh");
    EXPECT_EQ(view().note(), "");
}

// Nothing jumps: what was seen stays where it was while the comparison is made again, and there is
// no empty pane in between.
TEST_F(DiffChoiceWindowTest, TheOldTextStaysUntilTheNewOneIsThere) {
    open();
    launcher_->window()->view().choose(DiffChoice::UseLeft);
    EXPECT_TRUE(launcher_->busy());
    EXPECT_EQ(text_of(buffer_of(view().right())), "1\nmine\n3\n4\nmine too\n6\n");
    ASSERT_TRUE(settle());
    EXPECT_EQ(text_of(buffer_of(view().right())), "1\ntheirs\n3\n4\nmine too\n6\n");
}

// The buttons come and go with the changes, so the keyboard stays in the text.
TEST_F(DiffChoiceWindowTest, TheKeyboardStaysInTheRightPane) {
    places_ = {{1, 2, 1, 2}};
    open();
    GtkWindow* window = launcher_->window()->window();
    EXPECT_EQ(gtk_window_get_focus(window), view().right().view());
    press("win.keep-mine");
    EXPECT_EQ(gtk_window_get_focus(window), view().right().view());
}

// Counts a critical message in `data` (an int).
void count_critical(const gchar*, GLogLevelFlags, const gchar*, gpointer data) {
    ++*static_cast<int*>(data);
}

// The window closes, or the program ends, just as GTK begins to scroll the panes to another change
// of a text made anew: GTK ends the scroll as the window leaves the screen, and its own text view
// then set the value once more from inside, which broke GTK's count of its animations. The moment
// is a few turns of the main loop after the choice, so every one of the first `kTurns` is tried.
class DiffChoiceEndTest : public DiffChoiceWindowTest, public ::testing::WithParamInterface<bool> {
protected:
    static constexpr int kTurns = 4;
};

TEST_P(DiffChoiceEndTest, EndingAsThePanesBeginToScrollLogsNothing) {
    std::string same; // more lines than any window shows
    for (int row = 0; row < 300; ++row) {
        same += "the same\n";
    }
    file_ = std::make_shared<const std::string>("theirs\n" + same + "theirs too\n" + same);
    const std::string mine = "mine\n" + same + "mine too\n" + same;
    for (int turns = 0; turns < kTurns; ++turns) {
        text_ = mine;
        if (launcher_ == nullptr) {
            launcher_ = make_launcher();
        }
        open();
        press("win.toggle-folds"); // every line is shown
        GtkAdjustment* down =      // borrowed
            gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view().right().view()));
        press("win.next-change");
        double last = -1.0;
        ASSERT_TRUE(spin_until([down, &last] { // to the second change, and it has stopped
            const double before = last;
            last = gtk_adjustment_get_value(down);
            return last > 0.0 && last == before;
        }));
        press("win.use-left");
        for (int turn = 0; turn < turns; ++turn) {
            g_main_context_iteration(nullptr, FALSE);
        }
        int criticals = 0;
        const guint gobject =
            g_log_set_handler("GLib-GObject", G_LOG_LEVEL_CRITICAL, count_critical, &criticals);
        const guint gdk =
            g_log_set_handler("Gdk", G_LOG_LEVEL_CRITICAL, count_critical, &criticals);
        if (GetParam()) {
            launcher_.reset();
        } else {
            launcher_->window()->close();
        }
        g_log_remove_handler("GLib-GObject", gobject);
        g_log_remove_handler("Gdk", gdk);
        EXPECT_EQ(criticals, 0) << "after " << turns << " turns of the main loop";
    }
}

INSTANTIATE_TEST_SUITE_P(Ends, DiffChoiceEndTest, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool>& info) {
                             return info.param ? "TheProgramEnds" : "TheWindowCloses";
                         });

} // namespace
