// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the texts shown when a document is saved, closed or reopened: questions and status lines.

#include "core/save_messages.h"

#include "core/text_format.h"
#include "core/translate.h"

namespace vermilion {

OpenQuestion close_question(const std::string& title) {
    OpenQuestion question;
    question.message = fill(tr("Save changes to “{title}” before closing?"), {{"title", title}});
    question.detail = tr("If you don't save, your changes will be lost.");
    return question;
}

OpenQuestion changed_on_disk_question(const std::string& title) {
    OpenQuestion question;
    question.message =
        fill(tr("“{title}” has changed on disk since it was opened."), {{"title", title}});
    question.detail = tr("Saving replaces the version on disk with this one.");
    return question;
}

OpenQuestion reopen_question(const std::string& title, const std::string& encoding) {
    OpenQuestion question;
    question.message =
        fill(tr("Reopen “{title}” as {encoding}?"), {{"title", title}, {"encoding", encoding}});
    question.detail = tr("Discard Changes and Reopen loses your unsaved changes.");
    return question;
}

OpenQuestion already_open_error(const std::string& title) {
    OpenQuestion error;
    error.message = fill(tr("“{title}” is open in another tab."), {{"title", title}});
    error.detail = tr("Close that tab first, or choose another name.");
    return error;
}

std::string paragraph_separator_reason() {
    return fill(
        tr("The text holds a paragraph separator (U+2029), which cannot be saved. The file is "
           "as it was. To find the character, search for {pattern} with Regular expression "
           "ticked."),
        {{"pattern", "\\x{2029}"}});
}

OpenQuestion save_error(const std::string& title, const std::string& reason) {
    OpenQuestion error;
    error.message = fill(tr("Could not save “{title}”"), {{"title", title}});
    error.detail = reason;
    return error;
}

std::string saving_message(const std::string& title, int percent) {
    return fill(tr("Saving “{title}”… {percent}%"),
                {{"title", title}, {"percent", std::to_string(percent)}});
}

std::string saved_message(const std::string& title) {
    return fill(tr("Saved “{title}”."), {{"title", title}});
}

std::string busy_message(const std::string& title) {
    return fill(tr("Wait until “{title}” has finished loading or saving."), {{"title", title}});
}

std::string next_save_message(const TextFormat& format) {
    return fill(
        tr("The next save writes {encoding} with {ending} line endings."),
        {{"encoding", encoding_label(format)}, {"ending", line_ending_label(format.line_ending)}});
}

} // namespace vermilion
