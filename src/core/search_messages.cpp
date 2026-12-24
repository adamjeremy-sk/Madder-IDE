// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The status line texts of the Find and Replace windows.

#include "core/search_messages.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/count_text.h"
#include "core/translate.h"

namespace vermilion {

namespace {

std::string counted(const char* text, std::uint64_t count) {
    return fill(text, {{"count", with_commas(count)}});
}

} // namespace

std::string match_count_message(int position, int count) {
    if (count < 0) {
        return tr("Searching…");
    }
    if (count == 0) {
        return tr("Not found");
    }
    const std::uint64_t total = static_cast<std::uint64_t>(count);
    if (position >= 1 && position <= count) {
        // Translators: "3 of 12 matches", where the cursor is among all of them.
        return fill(tr_count("{position} of {count} match", "{position} of {count} matches", total),
                    {{"position", with_commas(static_cast<std::uint64_t>(position))},
                     {"count", with_commas(total)}});
    }
    return counted(tr_count("{count} match", "{count} matches", total), total);
}

std::string wrapped_message(bool forward) {
    return forward ? tr("Wrapped to the top") : tr("Wrapped to the bottom");
}

std::string replaced_message(std::uint64_t count, bool in_selection) {
    if (count == 0) {
        return in_selection ? tr("Nothing to replace in the selection") : tr("Nothing to replace");
    }
    return counted(in_selection
                       ? tr_count("Replaced {count} match in the selection",
                                  "Replaced {count} matches in the selection", count)
                       : tr_count("Replaced {count} match", "Replaced {count} matches", count),
                   count);
}

std::string replacing_message(std::uint64_t replaced, std::uint64_t total) {
    const bool known = total > 0 && replaced <= total;
    return fill(known ? tr("Replacing: {count} of about {total}") : tr("Replacing: {count}"),
                {{"count", with_commas(replaced)}, {"total", with_commas(total)}});
}

std::string replace_stopped_message(std::uint64_t replaced, bool in_selection) {
    if (replaced == 0) {
        return in_selection ? tr("Stopped, nothing was replaced in the selection")
                            : tr("Stopped, nothing was replaced");
    }
    return counted(in_selection
                       ? tr_count("Stopped after replacing {count} match in the selection",
                                  "Stopped after replacing {count} matches in the selection",
                                  replaced)
                       : tr_count("Stopped after replacing {count} match",
                                  "Stopped after replacing {count} matches", replaced),
                   replaced);
}

std::string search_gave_up_message() {
    return tr("Search stopped: the pattern is too costly here");
}

std::string replace_gave_up_message(std::uint64_t replaced, bool in_selection) {
    if (replaced == 0) {
        return in_selection ? tr("Stopped, nothing was replaced in the selection: the pattern is "
                                 "too costly here")
                            : tr("Stopped, nothing was replaced: the pattern is too costly here");
    }
    if (in_selection) {
        return counted(tr_count("Stopped after replacing {count} match in the selection: the "
                                "pattern is too costly here",
                                "Stopped after replacing {count} matches in the selection: the "
                                "pattern is too costly here",
                                replaced),
                       replaced);
    }
    return counted(
        tr_count("Stopped after replacing {count} match: the pattern is too costly here",
                 "Stopped after replacing {count} matches: the pattern is too costly here",
                 replaced),
        replaced);
}

// GLib writes "Error while compiling regular expression ‘(’ at char 1: missing terminating )", and
// the same in the language of the system: the reason follows the last number with a colon behind
// it, which in French has a space of some kind before it.
std::string error_reason(const std::string& message) {
    std::size_t colon = message.rfind(':');
    while (colon != std::string::npos && colon != 0) {
        std::size_t end = colon;
        for (const char* space : {" ", "\u00a0", "\u202f"}) {
            const std::size_t length = std::strlen(space);
            if (end >= length && message.compare(end - length, length, space) == 0) {
                end -= length;
                break;
            }
        }
        std::size_t digits = 0;
        while (digits < end && message[end - digits - 1] >= '0' &&
               message[end - digits - 1] <= '9') {
            ++digits;
        }
        const bool number = digits > 0 && digits < end && message[end - digits - 1] == ' ';
        if (number && colon + 2 < message.size() && message[colon + 1] == ' ') {
            return message.substr(colon + 2);
        }
        colon = message.rfind(':', colon - 1);
    }
    return message;
}

std::string pattern_problem_message(const std::string& message) {
    return fill(tr("Not a valid pattern: {reason}"), {{"reason", error_reason(message)}});
}

std::string replacement_problem_message(const std::string& message) {
    const std::string reason = error_reason(message);
    if (reason == message) {
        return message;
    }
    return fill(tr("Not a valid replacement: {reason}"), {{"reason", reason}});
}

std::string replace_read_only_message() {
    return tr("This document is read-only, so nothing can be replaced in it.");
}

} // namespace vermilion
