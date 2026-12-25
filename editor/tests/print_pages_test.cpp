// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of how lines are cut for printing and how rows fill pages.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/print_pages.h"

namespace {

using namespace vermilion;

using Pieces = std::vector<PrintPiece>;

// The pieces of `line`, and whether the next line begins a page.
Pieces pieces(const std::string& line, bool next = false) {
    bool new_page = !next;
    Pieces result = print_pieces(line, &new_page);
    EXPECT_EQ(new_page, next) << line.substr(0, 20);
    return result;
}

TEST(PrintPiecesTest, AShortLineIsOnePiece) {
    EXPECT_EQ(pieces(""), (Pieces{{0, 0, false}}));
    EXPECT_EQ(pieces("abc"), (Pieces{{0, 3, false}}));
    EXPECT_EQ(pieces(std::string(kMostInPiece, 'x')), (Pieces{{0, kMostInPiece, false}}));
}

TEST(PrintPiecesTest, APageBreakStandsBetweenPiecesAndIsInNone) {
    EXPECT_EQ(pieces("\fabc"), (Pieces{{1, 4, true}}));
    EXPECT_EQ(pieces("ab\fcd"), (Pieces{{0, 2, false}, {3, 5, true}}));
    EXPECT_EQ(pieces("abc\f", true), (Pieces{{0, 3, false}}));
    EXPECT_EQ(pieces("\f", true), (Pieces{}));
    EXPECT_EQ(pieces("\f\f\fa\f\f", true), (Pieces{{3, 4, true}}));
}

TEST(PrintPiecesTest, ALongLineIsCutAfterASpaceWhereThereIsOne) {
    std::string line(3 * kMostInPiece, 'x');
    line[kMostInPiece - 100] = ' ';
    const Pieces got = pieces(line);
    ASSERT_GE(got.size(), 3U);
    EXPECT_EQ(got[0], (PrintPiece{0, kMostInPiece - 99, false}));
    EXPECT_EQ(got[1], (PrintPiece{kMostInPiece - 99, 2 * kMostInPiece - 99, false}));
}

TEST(PrintPiecesTest, ACutNeverSplitsACharacter) {
    for (const char* character : {"\u00e9", "\u3042", "\U0001f600"}) {
        for (std::size_t shift = 0; shift < 4; ++shift) {
            std::string line(shift, 'x');
            while (line.size() < 3 * kMostInPiece) {
                line += character;
            }
            std::size_t at = 0;
            for (const PrintPiece& piece : pieces(line)) {
                EXPECT_EQ(piece.begin, at);
                EXPECT_LE(piece.end - piece.begin, kMostInPiece);
                EXPECT_NE(static_cast<unsigned char>(line[piece.begin]) & 0xC0U, 0x80U);
                at = piece.end;
            }
            EXPECT_EQ(at, line.size());
        }
    }
}

// Bytes that are no UTF-8 cannot come from a text buffer; the walk ends all the same.
TEST(PrintPiecesTest, ContinuationBytesAloneAreCutToo) {
    const std::string line(2 * kMostInPiece + 5, '\x80');
    std::size_t at = 0;
    for (const PrintPiece& piece : pieces(line)) {
        ASSERT_GT(piece.end, piece.begin);
        at = piece.end;
    }
    EXPECT_EQ(at, line.size());
}

RowPlace line(std::size_t index) {
    return RowPlace{index, 0, 0};
}

TEST(PageFlowTest, ATextWithoutRowsHasOnePage) {
    PageFlow flow(100.0);
    EXPECT_EQ(flow.pages(), (std::vector<RowPlace>{line(0)}));
    flow.break_page();
    EXPECT_EQ(flow.pages().size(), 1U);
}

TEST(PageFlowTest, ARowThatNoLongerFitsBeginsAPage) {
    PageFlow flow(100.0);
    for (std::size_t i = 0; i < 25; ++i) {
        flow.add_row(line(i), 10.0);
    }
    EXPECT_EQ(flow.pages(), (std::vector<RowPlace>{line(0), line(10), line(20)}));
}

TEST(PageFlowTest, ARowHigherThanAPageGetsOneOfItsOwn) {
    PageFlow flow(100.0);
    flow.add_row(line(0), 10.0);
    flow.add_row(line(1), 500.0);
    flow.add_row(line(2), 10.0);
    EXPECT_EQ(flow.pages(), (std::vector<RowPlace>{line(0), line(1), line(2)}));
}

TEST(PageFlowTest, PageBreaksMakeNoEmptyPages) {
    PageFlow flow(100.0);
    flow.break_page();
    flow.break_page();
    flow.add_row(line(3), 10.0);
    flow.break_page();
    flow.break_page();
    flow.add_row(line(5), 10.0);
    flow.add_row(line(6), 10.0);
    flow.break_page();
    EXPECT_EQ(flow.pages(), (std::vector<RowPlace>{line(3), line(5)}));
}

} // namespace
