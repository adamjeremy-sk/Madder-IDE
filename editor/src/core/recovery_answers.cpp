// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the start-up question offers and says besides the question: buttons, text check, messages.

#include "core/recovery_answers.h"

#include <cstring>

#include <glib.h>

#include "core/open_messages.h"
#include "core/translate.h"

namespace vermilion {

const char* recovery_answer_label(RecoveryAnswer answer) {
    switch (answer) {
    case RecoveryAnswer::Recover:
        return tr("Recover");
    case RecoveryAnswer::Compare:
        return tr("Compare");
    case RecoveryAnswer::Discard:
        return tr("Discard");
    case RecoveryAnswer::RecoverAll:
        return tr("Recover All");
    case RecoveryAnswer::DecideLater:
        return tr("Decide Later");
    }
    return "";
}

bool recovery_can_compare(const RecoveryItem& item, std::optional<std::int64_t> current_mtime_us) {
    return !item.damaged && recovery_path(item.header).has_value() && current_mtime_us.has_value();
}

std::vector<RecoveryAnswer> recovery_answers(const RecoveryItem& item, bool can_recover_all,
                                             bool can_compare) {
    std::vector<RecoveryAnswer> answers;
    if (!item.damaged) {
        answers.push_back(RecoveryAnswer::Recover);
    }
    if (!item.damaged && can_compare) {
        answers.push_back(RecoveryAnswer::Compare);
    }
    answers.push_back(RecoveryAnswer::Discard);
    if (!item.damaged && can_recover_all) {
        answers.push_back(RecoveryAnswer::RecoverAll);
    }
    answers.push_back(RecoveryAnswer::DecideLater);
    return answers;
}

std::optional<std::string> recovery_text_problem(std::string_view text) {
    if (!text.empty() && std::memchr(text.data(), '\0', text.size()) != nullptr) {
        return tr("the text contains a NUL character");
    }
    if (!g_utf8_validate(text.data(), static_cast<gssize>(text.size()), nullptr)) {
        return tr("the text is not valid UTF-8");
    }
    return std::nullopt;
}

RecoveryQuestion recovery_discard_question(const RecoveryItem& item) {
    RecoveryQuestion question;
    question.message = tr("Delete this copy?");
    if (item.damaged) {
        question.detail =
            fill(tr("The damaged recovery copy {file} will be deleted. This cannot be undone."),
                 {{"file", item.id + ".vrec"}});
    } else {
        question.detail =
            fill(tr("The recovery copy of “{title}” will be deleted. This cannot be undone."),
                 {{"title", recovery_name(item.header)}});
    }
    return question;
}

std::string recovered_untitled_message(const RecoveryHeader& header) {
    return fill(tr("Recovered the text of “{title}” as an untitled document, because that file is "
                   "already open."),
                {{"title", recovery_name(header)}});
}

std::string recovery_kept_message(std::size_t kept) {
    if (kept == 0) {
        return "";
    }
    return fill(
        tr_count("{count} recovery copy was kept. It is offered again at the next start.",
                 "{count} recovery copies were kept. They are offered again at the next start.",
                 kept),
        {{"count", std::to_string(kept)}});
}

} // namespace vermilion
