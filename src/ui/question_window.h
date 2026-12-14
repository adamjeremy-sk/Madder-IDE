// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The program's question window: a message, a detail line, an optional check box and buttons, the
// last one Cancel. Every question the editors ask is one (LB-27: GtkAlertDialog shows no title).

#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

namespace vermilion::ui {

// What a question shows.
struct Question {
    std::string message;              // the first line, in bold (the class "vm-ask-message")
    std::string detail;               // the line under it; none when empty
    std::vector<std::string> buttons; // left to right, the last one Cancel; none gives "Close"
    std::string check_label;          // a check box, not ticked at first; none when empty
};

// The answer: the place of the chosen button in Question::buttons (the last one for Escape and for
// the title bar's close button), and whether the check box was ticked, which is false whenever the
// last button is the answer or there is no check box.
using QuestionAnswer = std::function<void(int button, bool ticked)>;

// The name of the window's key controller, which answers Escape.
inline constexpr const char* kQuestionKeys = "vm-ask-keys";

// Shows `question` in a small modal window over `parent` (borrowed): titled shown_name()
// (ui/window_title.h), transient for `parent` and destroyed with it, not resizable, 420 pixels
// wide, with the classes "vm-main" (the classic look) and "vm-ask". The last button is the default
// button and has the focus, so Enter never goes ahead. `on_answer` (it may be empty) runs exactly
// once, from the main loop, after the window is destroyed; it never runs when `parent` is
// destroyed first (the window goes with it and nothing is answered). GTK owns the window: the
// result is borrowed, for the tests, and is gone once the question is answered.
GtkWindow* ask_question(GtkWindow* parent, const Question& question, QuestionAnswer on_answer);

} // namespace vermilion::ui
