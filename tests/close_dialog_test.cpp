// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the questions the editors ask (ui/close_dialog.h, ui/check_question.h) on a real display
// (the tests skip without one): each is a titled question window, and each answers as before.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <string>
#include <vector>

#include "question_test_util.h"
#include "test_app.h"
#include "ui/check_question.h"
#include "ui/close_dialog.h"

namespace {

using question_test::all_of;
using question_test::buttons_of;
using question_test::labels_of;
using question_test::press_escape;
using question_test::question_over;
using vermilion::ui::ask;
using vermilion::ui::ask_discard;
using vermilion::ui::ask_with_check;
using Strings = std::vector<std::string>;

bool g_display = false;

class CloseDialogTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        test_app::name_program();
        g_display = gtk_init_check();
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
    }

    // A question still open goes with its parent.
    void TearDown() override {
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // The question window that the last call made over the parent; the test fails without one.
    GtkWindow* question() {
        GtkWindow* window = question_over(parent_);
        EXPECT_NE(window, nullptr);
        return window;
    }

    GtkWindow* parent_ = nullptr;
};

TEST_F(CloseDialogTest, AskShowsATitledQuestionAndGivesThePlaceOfTheButton) {
    std::vector<int> answers;
    ask(parent_, "Save the changes to notes.txt?", "They are lost otherwise.",
        {"Save", "Close Without Saving", "Cancel"},
        [&answers](int button) { answers.push_back(button); });
    GtkWindow* window = question();
    ASSERT_NE(window, nullptr);
    EXPECT_STREQ(gtk_window_get_title(window), test_app::kProgramName);
    EXPECT_EQ(labels_of(window), (Strings{"Save", "Close Without Saving", "Cancel"}));
    EXPECT_EQ(gtk_window_get_default_widget(window), buttons_of(window)[2]);
    g_signal_emit_by_name(buttons_of(window)[1], "clicked");
    EXPECT_EQ(answers, (std::vector<int>{1}));
    EXPECT_EQ(question_over(parent_), nullptr);
}

TEST_F(CloseDialogTest, EscapeGivesTheLastPlace) {
    std::vector<int> answers;
    ask(parent_, "Delete the recovered copy?", "", {"Delete", "Cancel"},
        [&answers](int button) { answers.push_back(button); });
    GtkWindow* window = question();
    ASSERT_NE(window, nullptr);
    EXPECT_TRUE(press_escape(window));
    EXPECT_EQ(answers, (std::vector<int>{1}));
}

TEST_F(CloseDialogTest, AskDiscardRunsOnlyForTheDiscardButton) {
    int discarded = 0;
    ask_discard(parent_, "Reload notes.txt?", "Your changes are lost.", "Reload Anyway",
                [&discarded] { ++discarded; });
    GtkWindow* window = question();
    ASSERT_NE(window, nullptr);
    EXPECT_EQ(labels_of(window), (Strings{"Reload Anyway", "Cancel"}));
    g_signal_emit_by_name(buttons_of(window)[1], "clicked");
    EXPECT_EQ(discarded, 0);

    ask_discard(parent_, "Reload notes.txt?", "Your changes are lost.", "Reload Anyway",
                [&discarded] { ++discarded; });
    window = question();
    ASSERT_NE(window, nullptr);
    g_signal_emit_by_name(buttons_of(window)[0], "clicked");
    EXPECT_EQ(discarded, 1);
}

TEST_F(CloseDialogTest, AskWithCheckGivesGoAndTheTick) {
    std::vector<bool> goes;
    std::vector<bool> ticks;
    auto note = [&goes, &ticks](bool go, bool ticked) {
        goes.push_back(go);
        ticks.push_back(ticked);
    };
    ask_with_check(parent_, "Reload notes.txt?", "It is 12 MB.", "Reload", "Do not ask again",
                   note);
    GtkWindow* window = question();
    ASSERT_NE(window, nullptr);
    EXPECT_STREQ(gtk_window_get_title(window), test_app::kProgramName);
    EXPECT_EQ(labels_of(window), (Strings{"Reload", "Cancel"}));
    std::vector<GtkWidget*> checks = all_of(window, GTK_TYPE_CHECK_BUTTON);
    ASSERT_EQ(checks.size(), 1u);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(checks[0]), TRUE);
    g_signal_emit_by_name(buttons_of(window)[0], "clicked");

    ask_with_check(parent_, "Reload notes.txt?", "It is 12 MB.", "Reload", "Do not ask again",
                   note);
    window = question();
    ASSERT_NE(window, nullptr);
    checks = all_of(window, GTK_TYPE_CHECK_BUTTON);
    ASSERT_EQ(checks.size(), 1u);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(checks[0]), TRUE);
    EXPECT_TRUE(press_escape(window));
    EXPECT_EQ(goes, (std::vector<bool>{true, false}));
    EXPECT_EQ(ticks, (std::vector<bool>{true, false}));
}

TEST_F(CloseDialogTest, NothingIsAnsweredWhenTheParentGoesFirst) {
    int answered = 0;
    ask(parent_, "Save the changes?", "", {"Save", "Cancel"}, [&answered](int) { ++answered; });
    ASSERT_NE(question(), nullptr);
    gtk_window_destroy(parent_);
    parent_ = nullptr;
    EXPECT_EQ(answered, 0);
}

} // namespace
