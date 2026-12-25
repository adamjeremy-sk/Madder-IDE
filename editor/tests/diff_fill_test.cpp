// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of how a diff pane is filled: the colour of each row on each side, the runs of colours,
// the colour at a row, and the slices of the text.

#include "core/diff_fill.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "core/diff_engine.h"
#include "core/diff_rows.h"

namespace {

using vermilion::BlockKind;
using vermilion::DiffBlock;
using vermilion::DiffLayout;
using vermilion::DiffRow;
using vermilion::next_slice_end;
using vermilion::PaneSide;
using vermilion::row_shade;
using vermilion::RowKind;
using vermilion::RowShade;
using vermilion::shade_at;
using vermilion::shade_runs;
using vermilion::ShadeRun;

// One letter for a kind of row: S Same, C Changed, R Removed, A Added, M Marker.
RowKind kind_of(char letter) {
    if (letter == 'C') {
        return RowKind::Changed;
    }
    if (letter == 'R') {
        return RowKind::Removed;
    }
    if (letter == 'A') {
        return RowKind::Added;
    }
    if (letter == 'M') {
        return RowKind::Marker;
    }
    return RowKind::Same;
}

// A layout with one row per letter of `kinds` (the colours need no lines).
DiffLayout layout_of(std::string_view kinds) {
    DiffLayout layout;
    for (const char letter : kinds) {
        DiffRow row;
        row.kind = kind_of(letter);
        layout.rows.push_back(row);
    }
    return layout;
}

char letter_of(RowShade shade) {
    switch (shade) {
    case RowShade::None:
        return 'N';
    case RowShade::Removed:
        return 'R';
    case RowShade::Added:
        return 'A';
    case RowShade::Changed:
        return 'C';
    case RowShade::Filler:
        return 'F';
    case RowShade::Marker:
        return 'M';
    }
    return '?';
}

// "R1-3 F3-4": each run as its colour's letter, its first row and the row after its last.
std::string describe(const std::vector<ShadeRun>& runs) {
    std::string out;
    for (const ShadeRun& run : runs) {
        if (!out.empty()) {
            out += ' ';
        }
        out += letter_of(run.shade) + std::to_string(run.begin) + "-" + std::to_string(run.end);
    }
    return out;
}

std::string runs_of(std::string_view kinds, PaneSide side) {
    return describe(shade_runs(layout_of(kinds), side));
}

TEST(DiffFill, EachKindOfRowHasItsColourOnEachSide) {
    const auto shade = [](char letter, PaneSide side) {
        DiffRow row;
        row.kind = kind_of(letter);
        return row_shade(row, side);
    };
    EXPECT_EQ(shade('S', PaneSide::Left), RowShade::None);
    EXPECT_EQ(shade('S', PaneSide::Right), RowShade::None);
    EXPECT_EQ(shade('C', PaneSide::Left), RowShade::Changed);
    EXPECT_EQ(shade('C', PaneSide::Right), RowShade::Changed);
    EXPECT_EQ(shade('R', PaneSide::Left), RowShade::Removed);
    EXPECT_EQ(shade('R', PaneSide::Right), RowShade::Filler);
    EXPECT_EQ(shade('A', PaneSide::Left), RowShade::Filler);
    EXPECT_EQ(shade('A', PaneSide::Right), RowShade::Added);
    EXPECT_EQ(shade('M', PaneSide::Left), RowShade::Marker);
    EXPECT_EQ(shade('M', PaneSide::Right), RowShade::Marker);
}

TEST(DiffFill, NeighbouringRowsOfOneColourMakeOneRun) {
    EXPECT_EQ(runs_of("SRRACCSMSSR", PaneSide::Left), "R1-3 F3-4 C4-6 M7-8 R10-11");
    EXPECT_EQ(runs_of("SRRACCSMSSR", PaneSide::Right), "F1-3 A3-4 C4-6 M7-8 F10-11");
    EXPECT_EQ(runs_of("RARA", PaneSide::Left), "R0-1 F1-2 R2-3 F3-4");
    EXPECT_EQ(runs_of("RRAA", PaneSide::Left), "R0-2 F2-4");
    EXPECT_EQ(runs_of("RRAA", PaneSide::Right), "F0-2 A2-4");
    EXPECT_EQ(runs_of("CRC", PaneSide::Right), "C0-1 F1-2 C2-3");
}

TEST(DiffFill, SameRowsAndNoRowsGiveNoRuns) {
    EXPECT_TRUE(shade_runs(layout_of(""), PaneSide::Left).empty());
    EXPECT_TRUE(shade_runs(layout_of("SSS"), PaneSide::Left).empty());
    EXPECT_TRUE(shade_runs(layout_of("SSS"), PaneSide::Right).empty());
}

TEST(DiffFill, TheRunsOfALaidOutChangeIncludeTheMarkers) {
    // 14 same lines, 2 left lines replaced by 3 right lines, 14 same lines: each stretch keeps 3
    // rows of context next to the change and hides the other 11 behind a marker row.
    std::vector<DiffBlock> blocks(3);
    blocks[0] = DiffBlock{BlockKind::Same, 0, 14, 0, 14, false};
    blocks[1] = DiffBlock{BlockKind::Changed, 14, 16, 14, 17, false};
    blocks[2] = DiffBlock{BlockKind::Same, 16, 30, 17, 31, false};
    const DiffLayout layout = vermilion::diff_layout(blocks);
    ASSERT_EQ(layout.rows.size(), 33u);
    EXPECT_EQ(describe(shade_runs(layout, PaneSide::Left)), "M0-1 C15-17 F17-18 M21-22");
    EXPECT_EQ(describe(shade_runs(layout, PaneSide::Right)), "M0-1 C15-17 A17-18 M21-22");
}

TEST(DiffFill, TheColourAtARowIsThatOfTheRunHoldingIt) {
    const std::string kinds = "SRRACCSMSSR";
    const DiffLayout layout = layout_of(kinds);
    for (const PaneSide side : {PaneSide::Left, PaneSide::Right}) {
        const std::vector<ShadeRun> runs = shade_runs(layout, side);
        for (std::size_t r = 0; r < kinds.size(); ++r) {
            EXPECT_EQ(shade_at(runs, r), row_shade(layout.rows[r], side)) << "row " << r;
        }
        EXPECT_EQ(shade_at(runs, kinds.size()), RowShade::None);
        EXPECT_EQ(shade_at(runs, 1000000), RowShade::None);
    }
    EXPECT_EQ(shade_at({}, 0), RowShade::None);
    EXPECT_EQ(shade_at({}, 7), RowShade::None);
}

TEST(DiffFill, RunsAndColoursAgreeWithEveryRowOfRandomLayouts) {
    std::mt19937 random(20261129);
    const std::string letters = "SSSCRAM";
    for (int round = 0; round < 300; ++round) {
        std::string kinds(random() % 60, 'S');
        for (char& letter : kinds) {
            letter = letters[random() % letters.size()];
        }
        const DiffLayout layout = layout_of(kinds);
        for (const PaneSide side : {PaneSide::Left, PaneSide::Right}) {
            const std::vector<ShadeRun> runs = shade_runs(layout, side);
            for (std::size_t i = 0; i < runs.size(); ++i) {
                ASSERT_NE(runs[i].shade, RowShade::None);
                ASSERT_LT(runs[i].begin, runs[i].end);
                if (i > 0) {
                    ASSERT_LE(runs[i - 1].end, runs[i].begin);
                    if (runs[i - 1].end == runs[i].begin) {
                        ASSERT_NE(runs[i - 1].shade, runs[i].shade) << kinds;
                    }
                }
            }
            for (std::size_t r = 0; r <= kinds.size(); ++r) {
                const RowShade want =
                    r < kinds.size() ? row_shade(layout.rows[r], side) : RowShade::None;
                ASSERT_EQ(shade_at(runs, r), want) << kinds << " row " << r;
            }
        }
    }
}

TEST(DiffFill, ASliceEndsAfterTheLastLineEndThatFits) {
    const std::string text = "aa\nbbb\ncccc\n";
    EXPECT_EQ(next_slice_end(text, 0, 5), 3u);
    EXPECT_EQ(next_slice_end(text, 3, 5), 7u);
    EXPECT_EQ(next_slice_end(text, 7, 5), 12u);
    EXPECT_EQ(next_slice_end("ab\ncd\nef\n", 0, 3), 3u);
    EXPECT_EQ(next_slice_end("ab\ncd\nef\n", 0, 6), 6u);
}

TEST(DiffFill, ALineLongerThanTheTargetIsASliceOfItsOwn) {
    EXPECT_EQ(next_slice_end("aaaaaaaa\nb\n", 0, 4), 9u);
    EXPECT_EQ(next_slice_end("aaaaaaaa\nb\n", 9, 4), 11u);
    EXPECT_EQ(next_slice_end("x\naaaaaaaa\nb", 2, 4), 11u);
    EXPECT_EQ(next_slice_end("aaaaaaaa", 0, 4), 8u);
}

TEST(DiffFill, WhatIsLeftWithinTheTargetIsTheLastSlice) {
    EXPECT_EQ(next_slice_end("", 0, 4), 0u);
    EXPECT_EQ(next_slice_end("ab\nc", 3, 4), 4u);
    EXPECT_EQ(next_slice_end("ab\nc", 4, 4), 4u);
    EXPECT_EQ(next_slice_end("abc", 0, 3), 3u);
    EXPECT_EQ(next_slice_end("a\nbc", 0, 4), 4u);
    EXPECT_EQ(next_slice_end("abcd", 0, 3), 4u);
}

TEST(DiffFill, SlicesCoverRandomTextsInWholeLines) {
    std::mt19937 random(7);
    for (int round = 0; round < 300; ++round) {
        std::string text(random() % 200, 'x');
        for (char& c : text) {
            c = random() % 5 == 0 ? '\n' : 'x';
        }
        const std::size_t target = 1 + random() % 40;
        std::string joined;
        std::size_t from = 0;
        while (from < text.size()) {
            const std::size_t end = next_slice_end(text, from, target);
            ASSERT_GT(end, from);
            ASSERT_LE(end, text.size());
            const std::string_view slice = std::string_view(text).substr(from, end - from);
            if (end < text.size()) {
                // Only a text longer than the target is cut, and only after an LF.
                ASSERT_GT(text.size() - from, target);
                ASSERT_EQ(slice.back(), '\n') << text;
            }
            if (slice.size() > target) {
                // One line longer than the target: its LF, if it has one, is its last byte.
                const std::size_t lf = slice.find('\n');
                ASSERT_TRUE(lf == slice.size() - 1 || (lf == slice.npos && end == text.size()));
            } else if (end < text.size()) {
                // The last LF that fits: none in the rest of the target's reach.
                const std::size_t reach = std::min(from + target, text.size());
                ASSERT_GE(text.find('\n', end), reach);
            }
            joined += slice;
            from = end;
        }
        EXPECT_EQ(joined, text);
    }
}

TEST(DiffFill, TheConstantsAreAsDecided) {
    EXPECT_EQ(vermilion::kDiffFillSlice, 262144u);
    EXPECT_EQ(vermilion::kRowShadeCount, static_cast<std::size_t>(RowShade::Marker) + 1);
}

} // namespace
