// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The questions before something is lost, asked in the program's question window
// (ui/question_window.h).

#include "ui/close_dialog.h"

#include <utility>

#include "ui/question_window.h"

namespace vermilion::ui {

void ask(GtkWindow* parent, const std::string& message, const std::string& detail,
         const std::vector<std::string>& buttons, std::function<void(int)> on_answer) {
    Question question;
    question.message = message;
    question.detail = detail;
    question.buttons = buttons;
    ask_question(parent, question, [callback = std::move(on_answer)](int button, bool) {
        if (callback) {
            callback(button);
        }
    });
}

void ask_discard(GtkWindow* parent, const std::string& message, const std::string& detail,
                 const std::string& discard_label, std::function<void()> on_discard) {
    ask(parent, message, detail, {discard_label, "Cancel"},
        [callback = std::move(on_discard)](int button) {
            if (button == 0) {
                callback();
            }
        });
}

} // namespace vermilion::ui
