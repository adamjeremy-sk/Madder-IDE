// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the sheet of paper that the text is printed on, and of the messages about a print.

#include <gtest/gtest.h>

#include "core/print_messages.h"
#include "core/print_options.h"

namespace {

using namespace vermilion;

constexpr double kA4Width = 595.0;
constexpr double kA4Height = 842.0;

TEST(PrintPaperTest, TwentyMillimetresOnEverySide) {
    const PrintPaper paper = print_paper(kA4Width, kA4Height, PrintPaper{}, 1.0);
    EXPECT_DOUBLE_EQ(paper.width, kA4Width);
    EXPECT_DOUBLE_EQ(paper.height, kA4Height);
    for (const double edge : {paper.top, paper.bottom, paper.left, paper.right}) {
        EXPECT_NEAR(edge, 56.69, 0.01);
    }
}

TEST(PrintPaperTest, APrintersWiderEdgeWins) {
    PrintPaper hard;
    hard.left = 80.0;
    hard.top = 10.0;
    const PrintPaper paper = print_paper(kA4Width, kA4Height, hard, 1.0);
    EXPECT_DOUBLE_EQ(paper.left, 80.0);
    EXPECT_DOUBLE_EQ(paper.top, kPrintMargin);
    EXPECT_DOUBLE_EQ(paper.right, kPrintMargin);
}

TEST(PrintPaperTest, ASmallSheetKeepsRoomForText) {
    const PrintPaper label = print_paper(120.0, 100.0, PrintPaper{}, 1.0);
    EXPECT_NEAR(label.width - label.left - label.right, kLeastPrintArea, 0.01);
    EXPECT_NEAR(label.height - label.top - label.bottom, kLeastPrintArea, 0.01);
    EXPECT_DOUBLE_EQ(label.left, label.right);
    const PrintPaper stamp = print_paper(20.0, 20.0, PrintPaper{}, 1.0);
    EXPECT_NEAR(stamp.left + stamp.right, 0.0, 0.01);
    const PrintPaper none = print_paper(0.0, 0.0, PrintPaper{}, 1.0);
    EXPECT_NEAR(none.left + none.right, 0.0, 0.01);
}

TEST(PrintPaperTest, TheScaleIsTakenOutOfTheSheet) {
    const PrintPaper half = print_paper(kA4Width, kA4Height, PrintPaper{}, 0.5);
    EXPECT_DOUBLE_EQ(half.width, 2 * kA4Width);
    EXPECT_DOUBLE_EQ(half.left, 2 * kPrintMargin);
    const PrintPaper bad = print_paper(kA4Width, kA4Height, PrintPaper{}, 0.0);
    EXPECT_DOUBLE_EQ(bad.width, kA4Width);
}

TEST(PrintMessagesTest, PagesAreCounted) {
    EXPECT_EQ(printed_message("a.cpp", 1), "Printed \u201ca.cpp\u201d: 1 page.");
    EXPECT_EQ(printed_message("a.cpp", 12), "Printed \u201ca.cpp\u201d: 12 pages.");
    EXPECT_EQ(printed_to_file_message("a.cpp", "/home/ana/a.pdf", 2),
              "Printed \u201ca.cpp\u201d to /home/ana/a.pdf: 2 pages.");
}

TEST(PrintMessagesTest, WhenItDoesNotGoWell) {
    EXPECT_EQ(print_failed_message("a.cpp"), "Could not print \u201ca.cpp\u201d");
    EXPECT_EQ(still_printing_message("a.cpp"), "\u201ca.cpp\u201d is still being printed.");
    EXPECT_EQ(closing_after_print_message("a.cpp"),
              "Printing \u201ca.cpp\u201d, then closing. Close again to stop now.");
}

} // namespace
