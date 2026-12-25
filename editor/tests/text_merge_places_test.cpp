// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the places that a merge leaves open: which lines they name, how a comparison shows
// them, what each choice makes of them, and how a second merge carries them on.

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

#include "core/diff_choice.h"
#include "core/diff_engine.h"
#include "core/diff_rows.h"
#include "core/text_lines.h"
#include "core/text_merge.h"

namespace {

using vermilion::BlockKind;
using vermilion::can_choose;
using vermilion::choice_edit;
using vermilion::diff_around;
using vermilion::DiffChange;
using vermilion::DiffChoice;
using vermilion::DiffLayout;
using vermilion::DiffLimits;
using vermilion::DiffPlace;
using vermilion::DiffResult;
using vermilion::kNoPlace;
using vermilion::line_starts;
using vermilion::lines_of;
using vermilion::MergeEdit;
using vermilion::MergePlan;
using vermilion::plan_merge;

std::string applied(const std::string& text, const std::vector<MergeEdit>& edits) {
    const std::vector<std::size_t> starts = line_starts(text);
    std::string out = text;
    for (auto edit = edits.rbegin(); edit != edits.rend(); ++edit) {
        out.replace(starts[edit->begin], starts[edit->end] - starts[edit->begin], edit->text);
    }
    return out;
}

// `text` with the lines of `theirs` in every one of `places`.
std::string with_theirs(const std::string& text, const std::string& theirs,
                        const std::vector<DiffPlace>& places) {
    const std::vector<std::size_t> starts = line_starts(theirs);
    std::vector<MergeEdit> edits;
    for (const DiffPlace& place : places) {
        edits.push_back({place.b_begin, place.b_end,
                         std::string(lines_of(theirs, starts, place.a_begin, place.a_end))});
    }
    return applied(text, edits);
}

std::string places_text(const std::vector<DiffPlace>& places) {
    std::string out;
    for (const DiffPlace& place : places) {
        out += out.empty() ? "" : "; ";
        out += std::to_string(place.a_begin) + "-" + std::to_string(place.a_end) + "/" +
               std::to_string(place.b_begin) + "-" + std::to_string(place.b_end);
    }
    return out;
}

MergePlan plan(const std::string& base, const std::string& mine, const std::string& theirs,
               const std::vector<DiffPlace>& open = {}) {
    return plan_merge(base, mine, theirs, DiffLimits{}, {}, open);
}

TEST(TextLines, TheyBeginAfterEveryLineFeed) {
    EXPECT_EQ(line_starts(""), (std::vector<std::size_t>{0}));
    EXPECT_EQ(line_starts("a\n\nb"), (std::vector<std::size_t>{0, 2, 3, 4}));
    EXPECT_EQ(line_starts("a\n"), (std::vector<std::size_t>{0, 2}));
    EXPECT_EQ(lines_of("a\n\nb", line_starts("a\n\nb"), 1, 3), "\nb");
    EXPECT_EQ(lines_of("a\n", line_starts("a\n"), 1, 1), "");
}

TEST(MergePlaces, APlaceNamesTheLinesOfBothVersions) {
    // One line more of theirs above, so that the numbers differ.
    const MergePlan found = plan("1\n2\n3\n4\n5\n", "1\n2\n3\nmine\n5\n", "0\n1\n2\n3\nA\nB\n5\n");
    EXPECT_EQ(places_text(found.places), "4-6/4-5");
    const MergePlan gone = plan("1\n2\n3\n", "1\n3\n", "1\ntwo\n3\n");
    EXPECT_EQ(places_text(gone.places), "1-2/1-1");
}

TEST(MergePlaces, EachIsAChangeOfItsOwnInTheComparison) {
    const std::string mine = "1\nmine\n3\n4\n5\n6\n7\n";
    const std::string theirs = "1\ntheirs\n3\n4\n5\n6\nseven\n";
    const MergePlan found = plan("1\n2\n3\n4\n5\n6\n7\n", mine, theirs);
    const std::string merged = applied(mine, found.edits);
    const DiffResult result = diff_around(theirs, merged, found.places, DiffLimits{}, {});
    ASSERT_EQ(result.blocks.size(), 3u);
    EXPECT_EQ(result.blocks[1].kind, BlockKind::Changed);
    EXPECT_EQ(result.blocks[1].place, 0u);
    EXPECT_EQ(result.blocks[1].a_begin, 1u);
    EXPECT_EQ(result.blocks[1].b_end, 2u);
    EXPECT_FALSE(result.identical);
}

TEST(MergePlaces, APlaceWithTheSameLinesOnBothSidesIsNoChange) {
    const DiffResult result = diff_around("1\n2\n3\n", "1\n2\n3\n", {{1, 2, 1, 2}}, {}, {});
    EXPECT_TRUE(result.identical);
    const DiffResult other = diff_around("1\n2\n3\n", "1\n2\nx\n", {{1, 2, 1, 2}}, {}, {});
    ASSERT_EQ(other.blocks.size(), 2u);
    EXPECT_EQ(other.blocks[1].place, kNoPlace);
}

DiffChange only_change(const std::string& left, const std::string& right,
                       const std::vector<DiffPlace>& places = {}) {
    const DiffLayout layout =
        vermilion::diff_layout(diff_around(left, right, places, DiffLimits{}, {}).blocks);
    EXPECT_EQ(layout.changes.size(), 1u);
    return layout.changes.empty() ? DiffChange{} : layout.changes.front();
}

TEST(DiffChoice, UseLeftAndUseBoth) {
    const std::string left = "1\ntheirs\n3\n";
    const std::string right = "1\nmine\n3\n";
    const DiffChange change = only_change(left, right);
    EXPECT_EQ(applied(right, {choice_edit(left, right, change, DiffChoice::UseLeft)}), left);
    EXPECT_EQ(applied(right, {choice_edit(left, right, change, DiffChoice::UseBoth)}),
              "1\nmine\ntheirs\n3\n");
}

TEST(DiffChoice, BothAtAnEndWithoutALineEnd) {
    const std::string left = "1\ntheirs";
    const std::string right = "1\nmine";
    const DiffChange change = only_change(left, right);
    EXPECT_EQ(applied(right, {choice_edit(left, right, change, DiffChoice::UseBoth)}),
              "1\nmine\ntheirs");
    EXPECT_EQ(applied(right, {choice_edit(left, right, change, DiffChoice::UseLeft)}), left);
}

TEST(DiffChoice, WhatCanBeChosen) {
    const DiffChange both = only_change("a\n", "b\n");
    EXPECT_TRUE(can_choose(both, DiffChoice::UseLeft));
    EXPECT_TRUE(can_choose(both, DiffChoice::UseBoth));
    EXPECT_FALSE(can_choose(both, DiffChoice::KeepMine));
    EXPECT_FALSE(can_choose(only_change("1\n2\n", "1\n"), DiffChoice::UseBoth));
    EXPECT_FALSE(can_choose(only_change("1\n", "1\n2\n"), DiffChoice::UseBoth));
    EXPECT_TRUE(can_choose(only_change("a\n", "b\n", {{0, 1, 0, 1}}), DiffChoice::KeepMine));
}

// The file is written again while a place is open. Without the open places the second merge would
// see that the file did not change there any more, and forget that anybody had to choose.
TEST(MergePlaces, ASecondMergeKeepsWhatIsStillOpen) {
    const std::string first = "1\ntheirs\n3\n4\n5\n";
    const MergePlan one = plan("1\n2\n3\n4\n5\n", "1\nmine\n3\n4\n5\n", first);
    const std::string merged = applied("1\nmine\n3\n4\n5\n", one.edits);
    const MergePlan two = plan(first, merged, "0\n1\ntheirs\n3\n4\nfive\n", one.places);
    EXPECT_EQ(applied(merged, two.edits), "0\n1\nmine\n3\n4\nfive\n");
    EXPECT_EQ(places_text(two.places), "2-3/2-3");
    // Changed there once more: the newer lines are what can be chosen.
    const MergePlan three = plan(first, merged, "1\nnewer\nlines\n3\n4\n5\n", one.places);
    EXPECT_EQ(places_text(three.places), "1-3/1-2");
    // And once the file has the document's own lines there is nothing left to choose.
    EXPECT_TRUE(plan(first, merged, merged, one.places).places.empty());
}

TEST(MergePlaces, SpansOfCharactersBecomeWholeLines) {
    using vermilion::lines_of_spans;
    const std::string text = "\u00e9\u00e9\r\nb\rc\nend";
    const auto found = lines_of_spans(text, {{0, 1}, {4, 7}, {8, 11}});
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].begin, 0u);
    EXPECT_EQ(found[0].end, 1u);
    EXPECT_EQ(found[1].begin, 1u); // "b" and its CR, and "c"
    EXPECT_EQ(found[1].end, 3u);
    EXPECT_EQ(found[2].begin, 3u);
    EXPECT_EQ(found[2].end, 4u);
    const auto none = lines_of_spans(text, {{4, 4}});
    EXPECT_EQ(none[0].begin, 1u);
    EXPECT_EQ(none[0].end, 1u);
}

// Texts of a few kinds of lines, where the places of changes meet and lines repeat.
class Texts {
public:
    explicit Texts(unsigned seed) : random_(seed) {}
    unsigned below(unsigned limit) { return static_cast<unsigned>(random_() % limit); }

    std::string some(unsigned kinds) {
        std::string text;
        for (unsigned i = below(12); i > 0; --i) {
            text += std::string(1, static_cast<char>('a' + below(kinds))) + "\n";
        }
        if (below(3) == 0 && !text.empty()) {
            text.pop_back();
        }
        return text;
    }

    std::string changed(const std::string& text, unsigned kinds) {
        const std::vector<std::size_t> starts = line_starts(text);
        std::string out;
        for (std::size_t i = 0; i + 1 < starts.size(); ++i) {
            const unsigned what = below(8);
            if (what == 1 || what == 2) {
                out += std::string(1, static_cast<char>((what == 1 ? 'A' : 'a') + below(kinds)));
                out += "\n";
            }
            if (what > 1) {
                out += lines_of(text, starts, i, i + 1);
            }
        }
        if (below(6) == 0 && !out.empty() && out.back() == '\n') {
            out.pop_back();
        }
        return out;
    }

private:
    std::mt19937 random_;
};

TEST(MergePlaces, WhatHoldsForAnyThreeTexts) {
    Texts texts(20261224);
    std::size_t places = 0;
    for (int i = 0; i < 20000; ++i) {
        const unsigned kinds = 1 + texts.below(6);
        DiffLimits limits;
        if (texts.below(6) == 0) {
            limits.gap_cap = texts.below(4);
        }
        const std::string base = texts.some(kinds);
        const std::string mine = texts.changed(base, kinds);
        const std::string theirs = texts.changed(base, kinds);
        const MergePlan found = plan_merge(base, mine, theirs, limits, {});
        const std::string merged = applied(mine, found.edits);
        const std::string told = "BASE\n" + base + "\nMINE\n" + mine + "\nTHEIRS\n" + theirs +
                                 "\nMERGED\n" + merged + "\n" + places_text(found.places);
        places += found.places.size();
        // Merged from the other side with the other version chosen everywhere, it is the same text.
        const MergePlan turned = plan_merge(base, theirs, mine, limits, {});
        ASSERT_EQ(turned.places.size(), found.places.size()) << told;
        ASSERT_EQ(with_theirs(applied(theirs, turned.edits), mine, turned.places), merged) << told;
        // The comparison covers both texts, with every place in a block of its own.
        const DiffResult result = diff_around(theirs, merged, found.places, limits, {});
        std::size_t left = 0;
        std::size_t right = 0;
        std::vector<int> seen(found.places.size(), 0);
        for (const vermilion::DiffBlock& block : result.blocks) {
            ASSERT_TRUE(block.a_begin == left && block.b_begin == right) << told;
            left = block.a_end;
            right = block.b_end;
            if (block.place != kNoPlace) {
                ++seen[block.place];
                ASSERT_EQ(block.a_begin, found.places[block.place].a_begin) << told;
                ASSERT_EQ(block.b_end, found.places[block.place].b_end) << told;
            }
        }
        ASSERT_EQ(left, line_starts(theirs).size() - 1) << told;
        ASSERT_EQ(right, line_starts(merged).size() - 1) << told;
        ASSERT_EQ(seen, std::vector<int>(found.places.size(), 1)) << told;
        // Use Left on every change, from the last to the first, makes the left text.
        const DiffLayout layout = vermilion::diff_layout(result.blocks);
        std::vector<MergeEdit> edits;
        for (const DiffChange& change : layout.changes) {
            edits.push_back(choice_edit(theirs, merged, change, DiffChoice::UseLeft));
        }
        ASSERT_EQ(applied(merged, edits), theirs) << told;
    }
    EXPECT_GT(places, 5000u);
}

} // namespace
