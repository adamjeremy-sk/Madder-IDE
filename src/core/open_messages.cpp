// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the texts shown while a file is opened: the question, progress lines and the result.

#include "core/open_messages.h"

#include <glib.h>

#include "core/count_text.h"
#include "core/external_messages.h"
#include "core/text_format.h"
#include "core/translate.h"

namespace vermilion {

OpenQuestion open_question(const std::string& title, OpenWarning warning,
                           std::uint64_t longest_line) {
    OpenQuestion question;
    switch (warning) {
    case OpenWarning::Binary:
        question.message = fill(tr("“{title}” looks like a binary file."), {{"title", title}});
        question.detail =
            tr("It contains NUL characters. If you open it anyway, it opens read-only.");
        break;
    case OpenWarning::LongLine:
        question.message =
            fill(tr_count("“{title}” has a line of {count} character.",
                          "“{title}” has a line of {count} characters.", longest_line),
                 {{"title", title}, {"count", with_commas(longest_line)}});
        question.detail = tr("Lines this long can make the editor slow or stop responding.");
        break;
    case OpenWarning::None:
        break;
    }
    return question;
}

OpenQuestion large_file_question(const std::string& title, std::uint64_t size) {
    OpenQuestion question;
    question.message =
        fill(tr("“{title}” is {size}."), {{"title", title}, {"size", size_in_megabytes(size)}});
    question.detail = tr("Files this large can use several times their size in memory and make the "
                         "editor slow.");
    return question;
}

std::string checking_message(const std::string& title, int percent) {
    return fill(tr("Checking “{title}”… {percent}%"),
                {{"title", title}, {"percent", std::to_string(percent)}});
}

std::string waiting_message(const std::vector<std::string>& paths) {
    if (paths.empty()) {
        return {};
    }
    g_autofree char* title = g_filename_display_basename(paths.front().c_str());
    const std::size_t more = paths.size() - 1;
    if (more == 0) {
        return fill(tr("Waiting for “{title}”: its disk or network share does not answer yet."),
                    {{"title", title}});
    }
    return fill(tr_count("Waiting for “{title}” and {count} more: their disk or network share does "
                         "not answer yet.",
                         "Waiting for “{title}” and {count} more: their disk or network share does "
                         "not answer yet.",
                         more),
                {{"title", title}, {"count", std::to_string(more)}});
}

std::string loading_message(const std::string& title, int percent) {
    return fill(tr("Loading “{title}”… {percent}%"),
                {{"title", title}, {"percent", std::to_string(percent)}});
}

std::string loaded_message(const DocumentRecord& record) {
    if (record.read_only) {
        return fill(tr("Opened “{title}” read-only: it contains bytes that cannot be shown as "
                       "text."),
                    {{"title", record.title}});
    }
    const bool plain = record.format.encoding == TextEncoding::Utf8 && !record.format.bom;
    std::string message =
        fill(plain ? tr("Opened “{title}”.") : tr("Opened “{title}” as {encoding}."),
             {{"title", record.title}, {"encoding", encoding_label(record.format)}});
    if (record.mixed_line_endings) {
        message += " " + fill(tr("It has mixed line endings; saving makes them all {ending}."),
                              {{"ending", line_ending_label(record.format.line_ending)}});
    }
    return message;
}

} // namespace vermilion
