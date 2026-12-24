// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The plain messages of the diff window: why it cannot compare, identical texts, the formats.

#include "core/diff_messages.h"

#include "core/count_text.h"
#include "core/text_format.h"

namespace vermilion {

namespace {

// The label of one side: its encoding label, a comma, and either "mixed line endings" or its line
// ending label.
std::string side_label(const DiffSide& side) {
    std::string label = encoding_label(side.format);
    label += ", ";
    if (side.mixed_line_endings) {
        label += "mixed line endings";
    } else {
        label += line_ending_label(side.format.line_ending);
    }
    return label;
}

} // namespace

std::string side_problem_message(const DiffSide& side, std::string_view name,
                                 std::uint64_t long_line_limit) {
    switch (side.problem) {
    case SideProblem::None:
        return "";
    case SideProblem::TooLarge:
        return "Too large to compare: " + std::string(name) + " is over 10 MB.";
    case SideProblem::Binary:
        return "Cannot compare: " + std::string(name) + " looks like a binary file.";
    case SideProblem::LongLine:
        return "A line is too long to compare: " + std::string(name) + " has a line of " +
               with_commas(side.longest_line) + " characters, and the limit in Settings is " +
               with_commas(long_line_limit) + ".";
    case SideProblem::CannotDecode:
        return "Cannot compare: " + std::string(name) + " is not valid " +
               encoding_label(side.format) + ".";
    case SideProblem::TooManyLines:
        return "Too many lines to compare: " + std::string(name) + " has " +
               with_commas(side.lines) + " lines, and the limit is " + with_commas(kDiffMaxLines) +
               ".";
    }
    return "";
}

std::string identical_message() {
    return "The two texts are identical.";
}

std::string missing_message(std::string_view name) {
    return "Cannot compare: " + std::string(name) + " is missing.";
}

std::string read_error_message(std::string_view name, std::string_view reason) {
    return "Cannot compare: " + std::string(name) + " could not be read: " + std::string(reason);
}

std::string no_newline_note(std::string_view name) {
    return "No newline at the end of " + std::string(name);
}

std::string formats_text(const DiffSide& left, const DiffSide& right, std::string_view left_place,
                         std::string_view right_place) {
    const std::string left_label = side_label(left);
    const std::string right_label = side_label(right);
    if (left_label == right_label) {
        return left_label + " on both sides";
    }
    return left_label + " " + std::string(left_place) + "; " + right_label + " " +
           std::string(right_place);
}

std::string changed_note(std::string_view name) {
    std::string note(name);
    if (!note.empty() && note.front() >= 'a' && note.front() <= 'z') {
        note.front() = static_cast<char>(note.front() - 'a' + 'A');
    }
    return note + " has changed since this comparison. Refresh (F5) compares again.";
}

} // namespace vermilion
