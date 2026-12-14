// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The question with a check box, asked in the program's question window (ui/question_window.h).

#include "ui/check_question.h"

#include <utility>

#include "ui/question_window.h"

namespace vermilion::ui {

void ask_with_check(GtkWindow* parent, const std::string& message, const std::string& detail,
                    const std::string& go_label, const std::string& check_label,
                    std::function<void(bool go, bool ticked)> on_answer) {
    Question question;
    question.message = message;
    question.detail = detail;
    question.buttons = {go_label, "Cancel"};
    question.check_label = check_label;
    ask_question(parent, question, [callback = std::move(on_answer)](int button, bool ticked) {
        if (callback) {
            callback(button == 0, ticked);
        }
    });
}

} // namespace vermilion::ui
