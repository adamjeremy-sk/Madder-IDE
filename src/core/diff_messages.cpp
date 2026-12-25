// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The plain messages of the diff window: why it cannot compare, identical texts, the formats.

#include "core/diff_messages.h"

#include <glib.h>

#include "core/count_text.h"
#include "core/text_format.h"
#include "core/translate.h"

namespace vermilion {

namespace {

// The label of one side: its encoding label, a comma, and either "mixed line endings" or its line
// ending label.
std::string side_label(const DiffSide& side) {
    return encoding_label(side.format) + ", " +
           (side.mixed_line_endings ? tr("mixed line endings")
                                    : line_ending_label(side.format.line_ending));
}

} // namespace

std::string side_problem_message(const DiffSide& side, std::string_view name,
                                 std::uint64_t long_line_limit) {
    switch (side.problem) {
    case SideProblem::None:
        return "";
    case SideProblem::TooLarge:
        // Translators: in these messages {name} is "the file on disk", "the clipboard" or the like.
        return fill(tr("Too large to compare: {name} is over 10 MB."),
                    {{"name", std::string(name)}});
    case SideProblem::Binary:
        return fill(tr("Cannot compare: {name} looks like a binary file."),
                    {{"name", std::string(name)}});
    case SideProblem::LongLine:
        return fill(tr("A line is too long to compare: {name} has a line of {length} characters, "
                       "and the limit in Settings is {limit}."),
                    {{"name", std::string(name)},
                     {"length", with_commas(side.longest_line)},
                     {"limit", with_commas(long_line_limit)}});
    case SideProblem::CannotDecode:
        return fill(tr("Cannot compare: {name} is not valid {encoding}."),
                    {{"name", std::string(name)}, {"encoding", encoding_label(side.format)}});
    case SideProblem::TooManyLines:
        return fill(tr("Too many lines to compare: {name} has {count} lines, and the limit is "
                       "{limit}."),
                    {{"name", std::string(name)},
                     {"count", with_commas(side.lines)},
                     {"limit", with_commas(kDiffMaxLines)}});
    }
    return "";
}

std::string identical_message() {
    return tr("The two texts are identical.");
}

std::string missing_message(std::string_view name) {
    return fill(tr("Cannot compare: {name} is missing."), {{"name", std::string(name)}});
}

std::string read_error_message(std::string_view name, std::string_view reason) {
    return fill(tr("Cannot compare: {name} could not be read: {reason}"),
                {{"name", std::string(name)}, {"reason", std::string(reason)}});
}

std::string no_newline_note(std::string_view name) {
    return fill(tr("No newline at the end of {name}"), {{"name", std::string(name)}});
}

std::string formats_text(const DiffSide& left, const DiffSide& right, std::string_view left_place,
                         std::string_view right_place) {
    const std::string left_label = side_label(left);
    const std::string right_label = side_label(right);
    if (left_label == right_label) {
        return fill(tr("{format} on both sides"), {{"format", left_label}});
    }
    // Translators: "UTF-8, LF on disk; UTF-8, CRLF in the editor".
    return fill(tr("{left} {left_place}; {right} {right_place}"),
                {{"left", left_label},
                 {"left_place", std::string(left_place)},
                 {"right", right_label},
                 {"right_place", std::string(right_place)}});
}

std::string changed_note(std::string_view name) {
    const std::string note =
        fill(tr("{name} has changed since this comparison. Refresh (F5) compares again."),
             {{"name", std::string(name)}});
    const char* rest = g_utf8_next_char(note.c_str()); // a sentence begins with a capital
    g_autofree char* first = g_utf8_strup(note.c_str(), rest - note.c_str());
    return std::string(first) + rest;
}

} // namespace vermilion
