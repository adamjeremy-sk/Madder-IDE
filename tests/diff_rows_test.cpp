// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff rows: blocks laid out side by side, the pairing and the fillers, the changes,
// the fold rule, and the texts of the markers and of the status line.

#include "core/diff_rows.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using vermilion::BlockKind;
using vermilion::DiffBlock;
using vermilion::DiffChange;
using vermilion::DiffFold;
using vermilion::DiffLayout;
using vermilion::DiffRow;
using vermilion::kDiffNoLine;
using vermilion::RowKind;

using Blocks = std::vector<DiffBlock>;

// The number at the front of `s`, from its digits.
std::size_t number(std::string_view s) {
    std::size_t n = 0;
    for (const char c : s) {
        n = n * 10 + static_cast<std::size_t>(c - '0');
    }
    return n;
}

// Blocks from a list of items separated by spaces: "S3" is a Same block of 3 lines, "C2/1" a
// Changed block of 2 left and 1 right lines, "L2/1" the same but limited.
Blocks blocks(std::string_view spec) {
    Blocks out;
    std::size_t a = 0;
    std::size_t b = 0;
    std::size_t pos = 0;
    while (pos < spec.size()) {
        std::size_t space = spec.find(' ', pos);
        if (space == std::string_view::npos) {
            space = spec.size();
        }
        const std::string_view item = spec.substr(pos, space - pos);
        DiffBlock block;
        block.a_begin = a;
        block.b_begin = b;
        if (item[0] == 'S') {
            a += number(item.substr(1));
            b += number(item.substr(1));
        } else {
            const std::size_t slash = item.find('/');
            block.kind = BlockKind::Changed;
            block.limited = item[0] == 'L';
            a += number(item.substr(1, slash - 1));
            b += number(item.substr(slash + 1));
        }
        block.a_end = a;
        block.b_end = b;
        out.push_back(block);
        pos = space + 1;
    }
    return out;
}

std::string side(std::size_t line) {
    return line == kDiffNoLine ? "-" : std::to_string(line);
}

// The rows as text: a letter for the kind (S, C, R, A, M), then left.right ("-" for no line).
std::string rows_text(const DiffLayout& layout) {
    std::string out;
    for (const DiffRow& row : layout.rows) {
        const char* letters = "SCRAM";
        out += out.empty() ? "" : " ";
        out += letters[static_cast<int>(row.kind)];
        out += side(row.left) + "." + side(row.right);
    }
    return out;
}

// The changes as text: "r<rows> a<lines> b<lines>", with " L" when limited.
std::string changes_text(const DiffLayout& layout) {
    std::string out;
    for (const DiffChange& c : layout.changes) {
        out += out.empty() ? "" : "; ";
        out += "r" + std::to_string(c.row_begin) + "-" + std::to_string(c.row_end);
        out += " a" + std::to_string(c.a_begin) + "-" + std::to_string(c.a_end);
        out += " b" + std::to_string(c.b_begin) + "-" + std::to_string(c.b_end);
        out += c.limited ? " L" : "";
    }
    return out;
}

// The folds as text: "m<marker> <begin>-<end>".
std::string folds_text(const DiffLayout& layout) {
    std::string out;
    for (const DiffFold& f : layout.folds) {
        out += out.empty() ? "" : "; ";
        out += "m" + std::to_string(f.marker) + " " + std::to_string(f.begin) + "-" +
               std::to_string(f.end);
    }
    return out;
}

DiffLayout lay_out(std::string_view spec) {
    return vermilion::diff_layout(blocks(spec));
}

// The rows hidden by the fold rule, worked out from the blocks alone.
std::size_t expected_hidden(const Blocks& list, std::size_t& folds) {
    folds = 0;
    const bool any_change = std::any_of(
        list.begin(), list.end(), [](const DiffBlock& b) { return b.kind == BlockKind::Changed; });
    std::size_t hidden = 0;
    for (std::size_t i = 0; any_change && i < list.size(); ++i) {
        const std::size_t length = list[i].a_end - list[i].a_begin;
        const std::size_t keep = (i > 0 ? 3 : 0) + (i + 1 < list.size() ? 3 : 0);
        if (list[i].kind == BlockKind::Same && length >= keep + 10) {
            hidden += length - keep;
            ++folds;
        }
    }
    return hidden;
}

// Whether `layout` is a proper layout of `list`: every line once and in order on its side, the
// kinds fit their sides, the changes match the Changed blocks, the folds hide only Same rows and
// follow the fold rule, and every change keeps its context in view.
::testing::AssertionResult is_proper(const Blocks& list, const DiffLayout& layout) {
    const std::vector<DiffRow>& rows = layout.rows;
    std::size_t next_left = 0;
    std::size_t next_right = 0;
    std::vector<int> hidden(rows.size(), 0);
    for (const DiffFold& f : layout.folds) {
        if (f.begin != f.marker + 1 || f.end < f.begin || f.end > rows.size() ||
            rows[f.marker].kind != RowKind::Marker) {
            return ::testing::AssertionFailure() << "fold at " << f.marker << " is misplaced";
        }
        for (std::size_t r = f.begin; r < f.end; ++r) {
            hidden[r] = 1;
        }
    }
    std::size_t markers = 0;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const DiffRow& row = rows[r];
        const bool has_left = row.left != kDiffNoLine;
        const bool has_right = row.right != kDiffNoLine;
        const bool left_wanted = row.kind != RowKind::Added && row.kind != RowKind::Marker;
        const bool right_wanted = row.kind != RowKind::Removed && row.kind != RowKind::Marker;
        if (has_left != left_wanted || has_right != right_wanted) {
            return ::testing::AssertionFailure() << "row " << r << " has the wrong sides";
        }
        if ((has_left && row.left != next_left++) || (has_right && row.right != next_right++)) {
            return ::testing::AssertionFailure() << "row " << r << " is out of order";
        }
        if (hidden[r] != 0 && row.kind != RowKind::Same) {
            return ::testing::AssertionFailure() << "row " << r << " is hidden but not Same";
        }
        markers += row.kind == RowKind::Marker ? 1 : 0;
    }
    if (markers != layout.folds.size()) {
        return ::testing::AssertionFailure() << markers << " markers, " << layout.folds.size();
    }
    std::size_t change = 0;
    for (const DiffBlock& block : list) {
        if (block.kind != BlockKind::Changed) {
            continue;
        }
        if (change >= layout.changes.size()) {
            return ::testing::AssertionFailure() << "too few changes";
        }
        const DiffChange& c = layout.changes[change++];
        const std::size_t height =
            std::max(block.a_end - block.a_begin, block.b_end - block.b_begin);
        if (c.a_begin != block.a_begin || c.a_end != block.a_end || c.b_begin != block.b_begin ||
            c.b_end != block.b_end || c.limited != block.limited ||
            c.row_end - c.row_begin != height) {
            return ::testing::AssertionFailure() << "change " << change - 1 << " is wrong";
        }
        const std::size_t first = c.row_begin >= 3 ? c.row_begin - 3 : 0;
        const std::size_t last = std::min(rows.size(), c.row_end + 3);
        for (std::size_t r = first; r < last; ++r) {
            const bool inside = r >= c.row_begin && r < c.row_end;
            if (hidden[r] != 0 || rows[r].kind == RowKind::Marker ||
                (inside && rows[r].kind == RowKind::Same)) {
                return ::testing::AssertionFailure() << "change " << change - 1 << " near " << r;
            }
        }
    }
    if (change != layout.changes.size()) {
        return ::testing::AssertionFailure() << "too many changes";
    }
    std::size_t folds = 0;
    const std::size_t hidden_rows = expected_hidden(list, folds);
    if (folds != layout.folds.size() ||
        hidden_rows != static_cast<std::size_t>(std::count(hidden.begin(), hidden.end(), 1))) {
        return ::testing::AssertionFailure() << "the fold rule is not kept";
    }
    return ::testing::AssertionSuccess();
}

TEST(DiffRows, NoBlocksGiveNoRows) {
    const DiffLayout layout = vermilion::diff_layout({});
    EXPECT_TRUE(layout.rows.empty());
    EXPECT_TRUE(layout.changes.empty());
    EXPECT_TRUE(layout.folds.empty());
}

TEST(DiffRows, IdenticalTextsAreSameRowsAndNothingFolds) {
    const DiffLayout layout = lay_out("S100");
    ASSERT_EQ(layout.rows.size(), std::size_t{100});
    EXPECT_EQ(rows_text(lay_out("S3")), "S0.0 S1.1 S2.2");
    EXPECT_TRUE(layout.changes.empty());
    EXPECT_TRUE(layout.folds.empty());
    EXPECT_TRUE(is_proper(blocks("S100"), layout));
}

TEST(DiffRows, LinesOfAChangePairByPositionAndLeftoversFaceFillers) {
    EXPECT_EQ(rows_text(lay_out("S1 C1/1 S1")), "S0.0 C1.1 S2.2");
    EXPECT_EQ(rows_text(lay_out("C3/1")), "C0.0 R1.- R2.-");
    EXPECT_EQ(rows_text(lay_out("C1/3")), "C0.0 A-.1 A-.2");
    EXPECT_EQ(rows_text(lay_out("S1 C2/4 S1")), "S0.0 C1.1 C2.2 A-.3 A-.4 S3.5");
}

TEST(DiffRows, APureDeletionIsRemovedRowsAndAPureInsertionAddedRows) {
    EXPECT_EQ(rows_text(lay_out("S2 C1/0 S2 C0/2 S1")), "S0.0 S1.1 R2.- S3.2 S4.3 A-.4 A-.5 S5.6");
    EXPECT_EQ(rows_text(lay_out("C0/3")), "A-.0 A-.1 A-.2");
    EXPECT_EQ(rows_text(lay_out("C2/0")), "R0.- R1.-");
}

TEST(DiffRows, EveryChangedBlockIsOneChangeWithItsRowsAndLines) {
    const DiffLayout layout = lay_out("S1 C2/1 S2 C0/2 S1 L3/3");
    EXPECT_EQ(changes_text(layout), "r1-3 a1-3 b1-2; r5-7 a5-5 b4-6; r8-11 a6-9 b7-10 L");
    EXPECT_TRUE(is_proper(blocks("S1 C2/1 S2 C0/2 S1 L3/3"), layout));
}

TEST(DiffRows, AnUnchangedStretchBetweenTwoChangesFoldsFromTenHiddenRows) {
    // Sixteen rows keep three on each side and hide ten; fifteen would hide only nine.
    DiffLayout layout = lay_out("C1/1 S16 C1/1");
    EXPECT_EQ(rows_text(layout),
              "C0.0 S1.1 S2.2 S3.3 M-.- S4.4 S5.5 S6.6 S7.7 S8.8 S9.9 S10.10 S11.11 S12.12 "
              "S13.13 S14.14 S15.15 S16.16 C17.17");
    EXPECT_EQ(folds_text(layout), "m4 5-15");
    EXPECT_EQ(changes_text(layout), "r0-1 a0-1 b0-1; r18-19 a17-18 b17-18");
    layout = lay_out("C1/1 S15 C1/1");
    EXPECT_TRUE(layout.folds.empty());
    EXPECT_EQ(layout.rows.size(), std::size_t{17});
}

TEST(DiffRows, TheStretchAtTheStartKeepsContextOnlyBeforeTheFirstChange) {
    DiffLayout layout = lay_out("S13 C1/1");
    EXPECT_EQ(rows_text(layout), "M-.- S0.0 S1.1 S2.2 S3.3 S4.4 S5.5 S6.6 S7.7 S8.8 S9.9 S10.10 "
                                 "S11.11 S12.12 C13.13");
    EXPECT_EQ(folds_text(layout), "m0 1-11");
    layout = lay_out("S12 C1/1");
    EXPECT_TRUE(layout.folds.empty());
    EXPECT_EQ(layout.rows.size(), std::size_t{13});
}

TEST(DiffRows, TheStretchAtTheEndKeepsContextOnlyAfterTheLastChange) {
    DiffLayout layout = lay_out("C1/1 S13");
    EXPECT_EQ(rows_text(layout), "C0.0 S1.1 S2.2 S3.3 M-.- S4.4 S5.5 S6.6 S7.7 S8.8 S9.9 S10.10 "
                                 "S11.11 S12.12 S13.13");
    EXPECT_EQ(folds_text(layout), "m4 5-15");
    layout = lay_out("C1/1 S12");
    EXPECT_TRUE(layout.folds.empty());
}

TEST(DiffRows, MarkerRowsMoveTheRowsAfterThemButNotTheirLines) {
    const DiffLayout layout = lay_out("S13 C1/2 S1");
    EXPECT_EQ(rows_text(layout), "M-.- S0.0 S1.1 S2.2 S3.3 S4.4 S5.5 S6.6 S7.7 S8.8 S9.9 S10.10 "
                                 "S11.11 S12.12 C13.13 A-.14 S14.15");
    EXPECT_EQ(folds_text(layout), "m0 1-11");
    EXPECT_EQ(changes_text(layout), "r14-16 a13-14 b13-15");
}

TEST(DiffRows, EveryLongStretchFoldsAndTheNthMarkerBelongsToTheNthFold) {
    const Blocks list = blocks("S20 C1/1 S5 C2/2 S18 C0/1 S30");
    const DiffLayout layout = vermilion::diff_layout(list);
    EXPECT_TRUE(is_proper(list, layout));
    EXPECT_EQ(folds_text(layout), "m0 1-18; m32 33-45; m52 53-80");
    EXPECT_EQ(changes_text(layout), "r21-22 a20-21 b20-21; r27-29 a26-28 b26-28; r48-49 "
                                    "a46-46 b46-47");
}

TEST(DiffRows, AShortTextWithChangesOnlyHasNoFolds) {
    const DiffLayout layout = lay_out("C2/2 S3 C1/0");
    EXPECT_TRUE(layout.folds.empty());
    EXPECT_EQ(rows_text(layout), "C0.0 C1.1 S2.2 S3.3 S4.4 R5.-");
}

TEST(DiffRows, LayoutsOfTheEngineOnManyRandomPairsAreProper) {
    std::uint64_t state = 20261129;
    auto below = [&state](std::uint32_t limit) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>((state >> 33) % limit);
    };
    std::size_t folded = 0;
    for (int pair = 0; pair < 400; ++pair) {
        std::string a;
        std::string b;
        const std::uint32_t lines = 20 + below(200);
        for (std::uint32_t i = 0; i < lines; ++i) {
            const std::string line = "line " + std::to_string(i) + "\n";
            const std::uint32_t edit = below(30);
            a += edit == 0 ? "" : line;
            b += edit == 1 ? "" : (edit == 2 ? "new " + line : line);
            b += edit == 3 ? "added\n" : "";
        }
        const vermilion::DiffResult result = vermilion::diff_texts(a, b, {}, {});
        const DiffLayout layout = vermilion::diff_layout(result.blocks);
        ASSERT_TRUE(is_proper(result.blocks, layout)) << "pair " << pair;
        folded += layout.folds.size();
    }
    EXPECT_GT(folded, std::size_t{400});
}

TEST(DiffRows, TwentyThousandChangesAreLaidOutInOnePass) {
    std::string spec = "S20";
    for (int i = 0; i < 20000; ++i) {
        spec += " C1/1 S20";
    }
    const DiffLayout layout = lay_out(spec);
    EXPECT_EQ(layout.changes.size(), std::size_t{20000});
    EXPECT_EQ(layout.folds.size(), std::size_t{20001});
    EXPECT_EQ(layout.rows.size(), std::size_t{20001 * 20 + 20000 + 20001});
    // After the last change: three rows of context, the marker and seventeen hidden rows.
    EXPECT_EQ(layout.changes.back().row_begin, layout.rows.size() - 1 - (3 + 1 + 17));
}

TEST(DiffRows, TheMarkerTextCountsTheHiddenLines) {
    EXPECT_EQ(vermilion::fold_marker_text(42), "42 unchanged lines");
    EXPECT_EQ(vermilion::fold_marker_text(1), "1 unchanged line");
    EXPECT_EQ(vermilion::fold_marker_text(0), "0 unchanged lines");
    EXPECT_EQ(vermilion::fold_marker_text(1234567), "1,234,567 unchanged lines");
}

TEST(DiffRows, TheChangeTextNamesBothSidesAndTheirPlaces) {
    const DiffLayout layout = lay_out("S117 C7/10 S5");
    EXPECT_EQ(vermilion::change_text(layout, 0, "on disk", "in the editor"),
              "Change 1 of 1: lines 118 to 124 on disk, lines 118 to 127 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 0, "in a.txt", "in b.txt"),
              "Change 1 of 1: lines 118 to 124 in a.txt, lines 118 to 127 in b.txt");
}

TEST(DiffRows, TheChangeTextSaysLineForOneLineAndNoLinesForNone) {
    const DiffLayout layout = lay_out("S4 C1/1 S2 C0/3 S1 C2/0 S1 C1/2");
    const char* disk = "on disk";
    const char* editor = "in the editor";
    EXPECT_EQ(vermilion::change_text(layout, 0, disk, editor),
              "Change 1 of 4: line 5 on disk, line 5 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 1, disk, editor),
              "Change 2 of 4: no lines on disk, lines 8 to 10 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 2, disk, editor),
              "Change 3 of 4: lines 9 to 10 on disk, no lines in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 3, disk, editor),
              "Change 4 of 4: line 12 on disk, lines 13 to 14 in the editor");
}

TEST(DiffRows, TheChangeTextWritesCommasAndCountsAllChanges) {
    std::string spec = "S1233 C2/1";
    for (int i = 0; i < 1199; ++i) {
        spec += " S1 C1/1";
    }
    const DiffLayout layout = lay_out(spec);
    EXPECT_EQ(vermilion::change_text(layout, 0, "on disk", "in the editor"),
              "Change 1 of 1,200: lines 1,234 to 1,235 on disk, line 1,234 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 999, "on disk", "in the editor"),
              "Change 1,000 of 1,200: line 3,233 on disk, line 3,232 in the editor");
}

// Counted among themselves: what is left to decide is what matters while there is any.
TEST(DiffRows, TheChangeTextOfAnOpenPlaceSaysUndecided) {
    Blocks list = blocks("S4 C1/1 S2 C0/3 S1 C2/0 S1 C1/2");
    list[1].place = 0;
    list[5].place = 1;
    const DiffLayout layout = vermilion::diff_layout(list);
    EXPECT_EQ(layout.changes[0].place, 0u);
    EXPECT_EQ(layout.changes[1].place, vermilion::kNoPlace);
    EXPECT_EQ(layout.changes[2].place, 1u);
    EXPECT_EQ(vermilion::change_text(layout, 0, "on disk", "in the editor"),
              "Undecided 1 of 2: line 5 on disk, line 5 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 1, "on disk", "in the editor"),
              "Change 2 of 4: no lines on disk, lines 8 to 10 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 2, "on disk", "in the editor"),
              "Undecided 2 of 2: lines 9 to 10 on disk, no lines in the editor");
}

TEST(DiffRows, ALimitedChangeEndsWithTheNoteAndAWrongIndexGivesNothing) {
    const DiffLayout layout = lay_out("S2 L3/2 S1 C1/1");
    EXPECT_EQ(vermilion::change_text(layout, 0, "on disk", "in the editor"),
              "Change 1 of 2: lines 3 to 5 on disk, lines 3 to 4 in the editor. More than 10,000 "
              "lines differ here: shown as one replaced block");
    EXPECT_EQ(vermilion::change_text(layout, 1, "on disk", "in the editor"),
              "Change 2 of 2: line 7 on disk, line 6 in the editor");
    EXPECT_EQ(vermilion::change_text(layout, 2, "on disk", "in the editor"), "");
    EXPECT_EQ(vermilion::change_text(lay_out("S5"), 0, "on disk", "in the editor"), "");
}

} // namespace
