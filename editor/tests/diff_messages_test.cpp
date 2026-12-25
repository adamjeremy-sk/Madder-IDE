// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the plain messages of the diff window and of the text naming how both sides are stored.

#include "core/diff_messages.h"

#include <gtest/gtest.h>

#include <string>

namespace {

using vermilion::DiffSide;
using vermilion::LineEnding;
using vermilion::SideProblem;
using vermilion::TextEncoding;

DiffSide with_problem(SideProblem problem) {
    DiffSide side;
    side.problem = problem;
    return side;
}

DiffSide stored(TextEncoding encoding, bool bom, LineEnding ending, bool mixed) {
    DiffSide side;
    side.format.encoding = encoding;
    side.format.bom = bom;
    side.format.line_ending = ending;
    side.mixed_line_endings = mixed;
    return side;
}

TEST(DiffMessages, ASideWithoutAProblemHasNoMessage) {
    EXPECT_EQ(vermilion::side_problem_message(DiffSide{}, "the file on disk", 350000), "");
}

TEST(DiffMessages, EveryProblemHasItsMessage) {
    EXPECT_EQ(vermilion::side_problem_message(with_problem(SideProblem::TooLarge),
                                              "the file on disk", 350000),
              "Too large to compare: the file on disk is over 10 MB.");
    EXPECT_EQ(vermilion::side_problem_message(with_problem(SideProblem::Binary),
                                              "\u201cdata.bin\u201d", 350000),
              "Cannot compare: \u201cdata.bin\u201d looks like a binary file.");
    DiffSide side = with_problem(SideProblem::LongLine);
    side.longest_line = 1234567;
    EXPECT_EQ(vermilion::side_problem_message(side, "the text in the editor", 350000),
              "A line is too long to compare: the text in the editor has a line of 1,234,567 "
              "characters, and the limit in Settings is 350,000.");
    side = with_problem(SideProblem::CannotDecode);
    side.format.encoding = TextEncoding::Utf16Le;
    side.format.bom = true;
    EXPECT_EQ(vermilion::side_problem_message(side, "the file on disk", 350000),
              "Cannot compare: the file on disk is not valid UTF-16 LE.");
    side = with_problem(SideProblem::TooManyLines);
    side.lines = 1000001;
    EXPECT_EQ(vermilion::side_problem_message(side, "\u201ca.txt\u201d", 350000),
              "Too many lines to compare: \u201ca.txt\u201d has 1,000,001 lines, and the limit is "
              "1,000,000.");
}

TEST(DiffMessages, IdenticalMissingAndUnreadable) {
    EXPECT_EQ(vermilion::identical_message(), "The two texts are identical.");
    EXPECT_EQ(vermilion::missing_message("\u201cb.txt\u201d"),
              "Cannot compare: \u201cb.txt\u201d is missing.");
    EXPECT_EQ(vermilion::read_error_message("the file on disk", "Permission denied"),
              "Cannot compare: the file on disk could not be read: Permission denied");
}

TEST(DiffMessages, TheFormatsAreNamedOnceWhenBothSidesAreStoredAlike) {
    const DiffSide plain = stored(TextEncoding::Utf8, false, LineEnding::Lf, false);
    EXPECT_EQ(vermilion::formats_text(plain, plain, "on disk", "in the editor"),
              "UTF-8, LF on both sides");
    // Mixed line endings read the same whichever ending is the majority.
    EXPECT_EQ(vermilion::formats_text(stored(TextEncoding::Utf8, false, LineEnding::Lf, true),
                                      stored(TextEncoding::Utf8, false, LineEnding::CrLf, true),
                                      "on disk", "in the editor"),
              "UTF-8, mixed line endings on both sides");
}

TEST(DiffMessages, TheFormatsOfEachSideAreNamedWhenTheyDiffer) {
    EXPECT_EQ(vermilion::formats_text(stored(TextEncoding::Utf8, false, LineEnding::CrLf, false),
                                      stored(TextEncoding::Utf8, false, LineEnding::Lf, false),
                                      "on disk", "in the editor"),
              "UTF-8, CRLF on disk; UTF-8, LF in the editor");
    EXPECT_EQ(
        vermilion::formats_text(stored(TextEncoding::Utf8, true, LineEnding::Lf, true),
                                stored(TextEncoding::Windows1252, false, LineEnding::Cr, false),
                                "in a.txt", "in b.txt"),
        "UTF-8 with BOM, mixed line endings in a.txt; Windows-1252, CR in b.txt");
}

TEST(DiffMessages, TheNewlineNoteNamesItsSide) {
    EXPECT_EQ(vermilion::no_newline_note("the file on disk"),
              "No newline at the end of the file on disk");
    EXPECT_EQ(vermilion::no_newline_note("\"b.txt\""), "No newline at the end of \"b.txt\"");
}

} // namespace
