// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the question window on a real display (the tests skip without one): its title, its
// buttons and check box, and the one answer each way out gives.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <string>
#include <vector>

#include "question_test_util.h"
#include "test_app.h"
#include "ui/question_window.h"

namespace {

using question_test::all_of;
using question_test::buttons_of;
using question_test::is_shown;
using question_test::labels_of;
using question_test::press_escape;
using vermilion::ui::ask_question;
using vermilion::ui::Question;
using Strings = std::vector<std::string>;

bool g_display = false;

// What the answers were: the button and the tick of each call, and whether the question's window
// was still shown when it came, in order.
struct Answers {
    std::vector<int> buttons;
    std::vector<bool> ticks;
    std::vector<bool> shown;
};

class QuestionWindowTest : public ::testing::Test {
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

    // The reference on the question goes first: a window that is finalized after its parent
    // would reach back to the parent that is gone.
    void TearDown() override {
        if (held_ != nullptr) {
            g_object_unref(held_);
        }
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // Asks `question` over the parent, noting every answer; holds a reference on the window.
    GtkWindow* ask(const Question& question) {
        GtkWindow* window = ask_question(parent_, question, [this](int button, bool ticked) {
            answers_.buttons.push_back(button);
            answers_.ticks.push_back(ticked);
            answers_.shown.push_back(is_shown(asked_));
        });
        held_ = g_object_ref(window);
        asked_ = window;
        return window;
    }

    static Question three_buttons() {
        Question question;
        question.message = "Save the changes to notes.txt?";
        question.detail = "Your changes will be lost if you close without saving.";
        question.buttons = {"Save", "Close Without Saving", "Cancel"};
        return question;
    }

    GtkWindow* parent_ = nullptr;
    gpointer held_ = nullptr;
    GtkWindow* asked_ = nullptr; // the window ask() made last (held_ keeps it)
    Answers answers_;
};

TEST_F(QuestionWindowTest, ItIsATitledModalWindowOverItsParent) {
    GtkWindow* window = ask(three_buttons());
    EXPECT_STREQ(gtk_window_get_title(window), test_app::kProgramName);
    EXPECT_EQ(gtk_window_get_transient_for(window), parent_);
    EXPECT_TRUE(gtk_window_get_modal(window));
    EXPECT_TRUE(gtk_window_get_destroy_with_parent(window));
    EXPECT_FALSE(gtk_window_get_resizable(window));
    EXPECT_TRUE(gtk_widget_has_css_class(GTK_WIDGET(window), "vm-main"));
    EXPECT_TRUE(gtk_widget_has_css_class(GTK_WIDGET(window), "vm-ask"));
    EXPECT_TRUE(is_shown(window));
}

TEST_F(QuestionWindowTest, ItShowsTheMessageInBoldAndTheDetailUnderIt) {
    GtkWindow* window = ask(three_buttons());
    const std::vector<GtkWidget*> labels = all_of(window, GTK_TYPE_LABEL);
    std::vector<GtkWidget*> lines;
    for (GtkWidget* label : labels) {
        if (gtk_widget_get_ancestor(label, GTK_TYPE_BUTTON) == nullptr) {
            lines.push_back(label);
        }
    }
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(lines[0])), "Save the changes to notes.txt?");
    EXPECT_TRUE(gtk_widget_has_css_class(lines[0], "vm-ask-message"));
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(lines[1])),
                 "Your changes will be lost if you close without saving.");
    EXPECT_FALSE(gtk_widget_has_css_class(lines[1], "vm-ask-message"));
}

TEST_F(QuestionWindowTest, AnEmptyDetailShowsNoSecondLine) {
    Question question = three_buttons();
    question.detail.clear();
    GtkWindow* window = ask(question);
    std::size_t lines = 0;
    for (GtkWidget* label : all_of(window, GTK_TYPE_LABEL)) {
        lines += gtk_widget_get_ancestor(label, GTK_TYPE_BUTTON) == nullptr ? 1 : 0;
    }
    EXPECT_EQ(lines, 1u);
}

TEST_F(QuestionWindowTest, TheButtonsKeepTheirOrderAndTheLastIsTheDefault) {
    GtkWindow* window = ask(three_buttons());
    EXPECT_EQ(labels_of(window), (Strings{"Save", "Close Without Saving", "Cancel"}));
    const std::vector<GtkWidget*> buttons = buttons_of(window);
    ASSERT_EQ(buttons.size(), 3u);
    EXPECT_EQ(gtk_window_get_default_widget(window), buttons[2]);
    EXPECT_EQ(gtk_window_get_focus(window), buttons[2]);
    EXPECT_TRUE(all_of(window, GTK_TYPE_CHECK_BUTTON).empty());
}

TEST_F(QuestionWindowTest, NoButtonsGiveOneCloseButton) {
    Question question;
    question.message = "Could not save notes.txt";
    GtkWindow* window = ask(question);
    EXPECT_EQ(labels_of(window), (Strings{"Close"}));
    g_signal_emit_by_name(buttons_of(window)[0], "clicked");
    EXPECT_EQ(answers_.buttons, (std::vector<int>{0}));
}

TEST_F(QuestionWindowTest, EachButtonAnswersItsPlaceOnceAndClosesTheWindow) {
    GtkWindow* window = ask(three_buttons());
    const std::vector<GtkWidget*> buttons = buttons_of(window);
    ASSERT_EQ(buttons.size(), 3u);
    g_signal_emit_by_name(buttons[1], "clicked");
    EXPECT_EQ(answers_.buttons, (std::vector<int>{1}));
    EXPECT_EQ(answers_.ticks, (std::vector<bool>{false}));
    EXPECT_EQ(answers_.shown, (std::vector<bool>{false}));
    EXPECT_FALSE(is_shown(window));
}

TEST_F(QuestionWindowTest, EscapeAnswersTheLastButton) {
    GtkWindow* window = ask(three_buttons());
    EXPECT_TRUE(press_escape(window));
    EXPECT_EQ(answers_.buttons, (std::vector<int>{2}));
    EXPECT_FALSE(is_shown(window));
}

TEST_F(QuestionWindowTest, TheTitleBarsCloseButtonAnswersTheLastButton) {
    GtkWindow* window = ask(three_buttons());
    gtk_window_close(window);
    EXPECT_EQ(answers_.buttons, (std::vector<int>{2}));
    EXPECT_FALSE(is_shown(window));
}

TEST_F(QuestionWindowTest, TheCheckBoxCountsOnlyWithAButtonThatGoesAhead) {
    Question question;
    question.message = "Reload notes.txt?";
    question.buttons = {"Reload", "Cancel"};
    question.check_label = "Do not ask again";
    GtkWindow* window = ask(question);
    std::vector<GtkWidget*> checks = all_of(window, GTK_TYPE_CHECK_BUTTON);
    ASSERT_EQ(checks.size(), 1u);
    EXPECT_STREQ(gtk_check_button_get_label(GTK_CHECK_BUTTON(checks[0])), "Do not ask again");
    EXPECT_FALSE(gtk_check_button_get_active(GTK_CHECK_BUTTON(checks[0])));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(checks[0]), TRUE);
    g_signal_emit_by_name(buttons_of(window)[0], "clicked");
    EXPECT_EQ(answers_.buttons, (std::vector<int>{0}));
    EXPECT_EQ(answers_.ticks, (std::vector<bool>{true}));

    g_object_unref(held_);
    held_ = nullptr;
    window = ask(question);
    checks = all_of(window, GTK_TYPE_CHECK_BUTTON);
    ASSERT_EQ(checks.size(), 1u);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(checks[0]), TRUE);
    g_signal_emit_by_name(buttons_of(window)[1], "clicked");
    EXPECT_EQ(answers_.buttons, (std::vector<int>{0, 1}));
    EXPECT_EQ(answers_.ticks, (std::vector<bool>{true, false}));

    g_object_unref(held_);
    held_ = nullptr;
    window = ask(question);
    g_signal_emit_by_name(buttons_of(window)[0], "clicked");
    EXPECT_EQ(answers_.buttons, (std::vector<int>{0, 1, 0}));
    EXPECT_EQ(answers_.ticks, (std::vector<bool>{true, false, false}));
}

// The test's reference becomes a weak one first, so that the question can go with its parent.
TEST_F(QuestionWindowTest, NothingIsAnsweredWhenTheParentGoesFirst) {
    GtkWindow* window = ask(three_buttons());
    GWeakRef weak;
    g_weak_ref_init(&weak, window);
    g_object_unref(held_);
    held_ = nullptr;
    gtk_window_destroy(parent_);
    parent_ = nullptr;
    gpointer left = g_weak_ref_get(&weak);
    EXPECT_EQ(left, nullptr);
    if (left != nullptr) {
        g_object_unref(left);
    }
    g_weak_ref_clear(&weak);
    EXPECT_TRUE(answers_.buttons.empty());
}

TEST_F(QuestionWindowTest, AnEmptyAnswerIsAllowed) {
    GtkWindow* window = ask_question(parent_, three_buttons(), nullptr);
    held_ = g_object_ref(window);
    g_signal_emit_by_name(buttons_of(window)[0], "clicked");
    EXPECT_FALSE(is_shown(window));
}

} // namespace
