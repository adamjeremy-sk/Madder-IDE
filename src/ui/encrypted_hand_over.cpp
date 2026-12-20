// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Hands a file inside an open encrypted project to Vermilion IDE, or refuses it.

#include "ui/encrypted_hand_over.h"

#include <glib.h>

#include "core/editor_program.h"
#include "core/encrypted_messages.h"
#include "ui/ide_open.h"
#include "ui/recent_forget.h"

namespace vermilion::ui {

namespace {

// An error and its status line.
void refuse(const EncryptedHandOver::Callbacks& callbacks, const OpenQuestion& problem) {
    callbacks.message(problem.message + ".");
    callbacks.error(problem.message, problem.detail);
}

} // namespace

EncryptedHandOver::EncryptedHandOver(RecoveryProgram program, Callbacks callbacks)
    : program_(program), callbacks_(std::move(callbacks)), wait_ms_(kIdeWaitMs) {}

void EncryptedHandOver::take(const std::string& path, const std::string& title,
                             const EncryptedPlace& place) const {
    forget_recent_file(path);
    if (encrypted_file_action(program_) == EncryptedFileAction::HandOver) {
        hand_over(path, title);
        return;
    }
    refuse(callbacks_, encrypted_open_refusal(title, place));
}

// The answer comes on the main loop, perhaps seconds later; it is dropped once this object (the
// window's) is gone, and uses copies of the callbacks, so a moved object answers too.
void EncryptedHandOver::hand_over(const std::string& path, const std::string& title) const {
    const char* variable = g_getenv("PATH"); // borrowed
    IdeOpenRules rules;
    rules.search_path = search_path_ ? *search_path_ : std::string(variable ? variable : "");
    rules.wait_ms = wait_ms_;
    const std::weak_ptr<bool> alive = alive_;
    const Callbacks callbacks = callbacks_;
    open_in_ide(path, rules, [alive, callbacks, title](const std::string& why) {
        if (alive.expired()) {
            return;
        }
        if (why.empty()) {
            callbacks.message(handed_over_message(title));
            return;
        }
        refuse(callbacks, hand_over_error(title, why));
    });
}

} // namespace vermilion::ui
