// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the merge of two versions of a text: what is taken, what stays, and what must hold for
// any three texts, tried on many made by a fixed random generator.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "core/text_merge.h"

namespace {

using vermilion::DiffLimits;
using vermilion::DiffStatus;
using vermilion::edits_in_characters;
using vermilion::MergePlan;
using vermilion::plan_merge;
using vermilion::TextEdit;

MergePlan plan(const std::string& base, const std::string& mine, const std::string& theirs) {
    return plan_merge(base, mine, theirs, DiffLimits{}, {});
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t begin = 0;
    while (begin < text.size()) {
        const std::size_t found = text.find('\n', begin);
        const std::size_t end = found == std::string::npos ? text.size() : found + 1;
        lines.push_back(text.substr(begin, end - begin));
        begin = end;
    }
    return lines;
}

std::string join(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += line;
    }
    return text;
}

std::string applied(const std::string& mine, const MergePlan& plan) {
    std::vector<std::string> lines = lines_of(mine);
    for (auto edit = plan.edits.rbegin(); edit != plan.edits.rend(); ++edit) {
        EXPECT_LE(edit->begin, edit->end);
        EXPECT_LE(edit->end, lines.size());
        const auto at = lines.begin() + static_cast<std::ptrdiff_t>(edit->begin);
        const std::vector<std::string> added = lines_of(edit->text);
        lines.insert(lines.erase(at, at + static_cast<std::ptrdiff_t>(edit->end - edit->begin)),
                     added.begin(), added.end());
    }
    return join(lines);
}

std::string merged(const std::string& base, const std::string& mine, const std::string& theirs) {
    return applied(mine, plan(base, mine, theirs));
}

TEST(TextMerge, ChangesInDifferentPlacesAreBothThere) {
    const MergePlan found =
        plan("1\n2\n3\n4\n5\n6\n7\n", "1\nmine\n3\n4\n5\n6\n7\n", "1\n2\n3\n4\ntheirs\n6\n");
    EXPECT_EQ(found.taken, 2u);
    EXPECT_EQ(found.places.size(), 0u);
    EXPECT_EQ(applied("1\nmine\n3\n4\n5\n6\n7\n", found), "1\nmine\n3\n4\ntheirs\n6\n");
}

TEST(TextMerge, WhereBothChangedTheSameLineMineStays) {
    const std::string mine = "1\nmine\n3\n4\n5\n";
    const MergePlan found = plan("1\n2\n3\n4\n5\n", mine, "1\ntheirs\n3\n4\nfive\n");
    EXPECT_EQ(found.taken, 1u);
    EXPECT_EQ(found.places.size(), 1u);
    EXPECT_EQ(applied(mine, found), "1\nmine\n3\n4\nfive\n");
}

// As Git has it: two changes with no line between them belong together.
TEST(TextMerge, ChangesThatTouchAreOnePlace) {
    const std::string mine = "1\nmine\n3\n4\n";
    const MergePlan touching = plan("1\n2\n3\n4\n", mine, "1\n2\ntheirs\n4\n");
    EXPECT_EQ(touching.places.size(), 1u);
    EXPECT_TRUE(touching.edits.empty());
    EXPECT_EQ(merged("1\n2\n3\n4\n", mine, "1\n2\n3\ntheirs\n"), "1\nmine\n3\ntheirs\n");
}

TEST(TextMerge, LinesAddedAtTheSamePlaceAreOnePlace) {
    const std::string mine = "1\nmine\n2\n";
    const MergePlan found = plan("1\n2\n", mine, "1\ntheirs\n2\n");
    EXPECT_EQ(found.places.size(), 1u);
    EXPECT_EQ(applied(mine, found), mine);
}

TEST(TextMerge, TheSameChangeOnBothSidesIsNothing) {
    const std::string mine = "1\nsame\n3\n4\nmine\n";
    const MergePlan found = plan("1\n2\n3\n4\n5\n", mine, "1\nsame\n3\n4\n5\n");
    EXPECT_EQ(found.taken, 0u);
    EXPECT_EQ(found.places.size(), 0u);
    EXPECT_TRUE(found.edits.empty());
}

TEST(TextMerge, OnePlaceMayHoldSeveralChanges) {
    // Mine is one long change over two of theirs.
    const std::string mine = "a\nb\nc\nd\ne\n9\n";
    const MergePlan found = plan("1\n2\n3\n4\n5\n9\n", mine, "one\n2\n3\n4\nfive\n9\n");
    EXPECT_EQ(found.taken, 0u);
    EXPECT_EQ(found.places.size(), 1u);
    EXPECT_EQ(applied(mine, found), mine);
}

TEST(TextMerge, AnEmptyTextOnEitherSide) {
    EXPECT_EQ(merged("", "", "new\n"), "new\n");
    EXPECT_EQ(merged("old\n", "old\n", ""), "");
    EXPECT_EQ(merged("old\n", "", "old\n"), "");
    EXPECT_EQ(merged("", "", ""), "");
    EXPECT_EQ(merged("", "mine\n", "theirs\n"), "mine\n");
}

// A last line without a line end is another line than the same one with it.
TEST(TextMerge, TheEndOfTheLastLineIsMergedToo) {
    EXPECT_EQ(merged("1\n2\n3", "one\n2\n3", "1\n2\n3\n4\n"), "one\n2\n3\n4\n");
    EXPECT_EQ(merged("1\n2\n3\n", "one\n2\n3\n", "1\n2\n3"), "one\n2\n3");
    EXPECT_EQ(merged("1\n2\n3", "1\n2\n3\nmine", "one\n2\n3"), "one\n2\n3\nmine");
}

TEST(TextMerge, AStoppedMergeGivesNothing) {
    const MergePlan found =
        plan_merge("1\n2\n", "1\nmine\n", "1\n2\n3\n", DiffLimits{}, [] { return true; });
    EXPECT_EQ(found.status, DiffStatus::Cancelled);
    EXPECT_TRUE(found.edits.empty());
}

TEST(TextMerge, TheEditsAreGivenInCharactersOfTheOriginalText) {
    // Two-byte letters, a letter of four bytes, and line ends of every kind.
    const std::string original = "\u00e9\u00e9\r\nb\rc\n\U0001F600\n\nend";
    const std::vector<TextEdit> edits =
        edits_in_characters(original, {{0, 1, "x\n"}, {2, 3, ""}, {4, 4, "new\n"}, {6, 6, "!"}});
    ASSERT_EQ(edits.size(), 4u);
    EXPECT_EQ(edits[0].begin, 0u);
    EXPECT_EQ(edits[0].end, 4u); // two letters, CR and LF
    EXPECT_EQ(edits[0].text, "x\n");
    EXPECT_EQ(edits[1].begin, 6u); // after "b" and its CR
    EXPECT_EQ(edits[1].end, 8u);
    EXPECT_EQ(edits[2].begin, 10u); // after the face and its LF
    EXPECT_EQ(edits[2].end, 10u);
    EXPECT_EQ(edits[3].begin, 14u); // the end of the text
    EXPECT_EQ(edits[3].end, 14u);
}

// Three texts from a small set of lines, so that lines repeat and the places of changes meet.
class RandomTexts {
public:
    explicit RandomTexts(unsigned seed) : random_(seed) {}

    std::vector<std::string> base() {
        kinds_ = 2 + below(12);
        std::vector<std::string> lines(static_cast<std::size_t>(below(below(10) == 0 ? 60 : 14)));
        for (std::string& line : lines) {
            line = common();
        }
        return lines;
    }

    std::vector<std::string> changed(std::vector<std::string> lines, const char* own) {
        for (int i = below(5); i > 0; --i) {
            const auto at = lines.begin() + below(static_cast<int>(lines.size()) + 1);
            const std::string line =
                below(2) == 0 ? common() : own + std::to_string(++made_) + "\n";
            if (below(3) == 0 || at == lines.end()) {
                lines.insert(at, line);
            } else if (below(2) == 0) {
                *at = line;
            } else {
                lines.erase(at, at + std::min<std::ptrdiff_t>(lines.end() - at, 1 + below(3)));
            }
        }
        return lines;
    }

    // Now and then without the last line end.
    std::string text(const std::vector<std::string>& lines) {
        std::string all = join(lines);
        if (!all.empty() && below(4) == 0) {
            all.pop_back();
        }
        return all;
    }

    int below(int limit) { return static_cast<int>(random_() % static_cast<unsigned>(limit)); }

private:
    std::string common() { return std::string(1, static_cast<char>('a' + below(kinds_))) + "\n"; }

    std::mt19937 random_;
    int kinds_ = 2;
    int made_ = 0;
};

std::map<std::string, int> counted(const std::string& text) {
    std::map<std::string, int> count;
    for (const std::string& line : lines_of(text)) {
        ++count[line];
    }
    return count;
}

// Whether `whole` has every line that `version` has more of than `base`.
bool has_what_is_new(const std::string& whole, const std::string& version,
                     const std::string& base) {
    std::map<std::string, int> in_whole = counted(whole);
    std::map<std::string, int> in_base = counted(base);
    for (const auto& [line, count] : counted(version)) {
        if (in_whole[line] < count - in_base[line]) {
            return false;
        }
    }
    return true;
}

TEST(TextMerge, NothingOfMineIsEverLost) {
    RandomTexts random(20261223);
    int clean = 0;
    int clashes = 0;
    for (int i = 0; i < 20000; ++i) {
        const std::vector<std::string> start = random.base();
        const std::string base = random.text(start);
        const std::string mine = random.text(random.changed(start, "mine "));
        const std::string theirs = random.text(random.changed(start, "theirs "));
        const std::string three = "BASE\n" + base + "\nMINE\n" + mine + "\nTHEIRS\n" + theirs;
        DiffLimits limits;
        if (i % 20 == 0) {
            limits.gap_cap = 2; // as for a very large change
        }
        const MergePlan found = plan_merge(base, mine, theirs, limits, {});
        const std::string result = applied(mine, found);
        ASSERT_TRUE(has_what_is_new(result, mine, base)) << three;
        if (found.places.empty()) {
            ++clean;
            ASSERT_TRUE(has_what_is_new(result, theirs, base)) << three;
            const MergePlan turned = plan_merge(base, theirs, mine, limits, {});
            ASSERT_EQ(turned.places.size(), 0u) << three;
            ASSERT_EQ(applied(theirs, turned), result) << three;
        } else {
            ++clashes;
        }
        ASSERT_EQ(merged(base, base, theirs), theirs) << three;
        ASSERT_TRUE(plan(base, mine, base).edits.empty()) << three;
        ASSERT_TRUE(plan(base, mine, mine).edits.empty()) << three;
        const MergePlan again = plan(theirs, result, theirs);
        ASSERT_TRUE(again.edits.empty() && again.places.empty()) << three;
    }
    EXPECT_GT(clean, 5000);
    EXPECT_GT(clashes, 5000);
}

// The edits applied to a text, from the last to the first.
std::string applied(const std::string& original, const std::vector<vermilion::TextEdit>& edits) {
    std::string text = original; // of one-byte characters here
    for (auto edit = edits.rbegin(); edit != edits.rend(); ++edit) {
        text.replace(edit->begin, edit->end - edit->begin, edit->text);
    }
    return text;
}

TEST(TextMerge, ManyEditsAreJoinedIntoAFewWithTheSameEffect) {
    std::string original;
    std::vector<vermilion::TextEdit> edits;
    for (std::size_t i = 0; i < 100; ++i) {
        const std::size_t at = original.size();
        original += "line " + std::to_string(i) + "\n";
        if (i % 3 == 0) {
            edits.push_back({at, original.size(), "new\n"});
        } else if (i % 3 == 1) {
            edits.push_back({at, at, "more\n"});
        }
    }
    const std::string wanted = applied(original, edits);
    for (const std::size_t most : {1u, 2u, 7u, 66u, 67u, 1000u}) {
        const vermilion::GatheredEdits gathered = vermilion::gather_edits(original, edits, most);
        EXPECT_LE(gathered.edits.size(), most);
        EXPECT_EQ(applied(original, gathered.edits), wanted) << most;
        EXPECT_EQ(gathered.moves.empty(), edits.size() <= most) << most;
    }
}

TEST(TextMerge, JoinedEditsCountCharactersAndNotBytes) {
    const std::string original = "\u00e9\u00e9\n\U0001F600b\nc\u00e9\n"; // starts at 0, 3 and 6
    const std::vector<vermilion::TextEdit> edits{{0, 3, "\u00fc\n"}, {6, 9, "end\n"}};
    const vermilion::GatheredEdits gathered = vermilion::gather_edits(original, edits, 1);
    ASSERT_EQ(gathered.edits.size(), 1u);
    EXPECT_EQ(gathered.edits[0].begin, 0u);
    EXPECT_EQ(gathered.edits[0].end, 9u);
    EXPECT_EQ(gathered.edits[0].text, "\u00fc\n\U0001F600b\nend\n");
    ASSERT_EQ(gathered.moves.size(), 2u);
    EXPECT_EQ(gathered.moves[0].characters, 2u);
}

TEST(TextMerge, ACursorGoesWithItsLine) {
    // Two lines come before character 10, characters 20 to 30 go for one of 4.
    const std::vector<vermilion::TextMove> moves{{10, 10, 8}, {20, 30, 4}};
    EXPECT_EQ(vermilion::moved_offset(moves, 9), 9u);
    EXPECT_EQ(vermilion::moved_offset(moves, 10), 18u);
    EXPECT_EQ(vermilion::moved_offset(moves, 19), 27u);
    EXPECT_EQ(vermilion::moved_offset(moves, 20), 32u); // behind the new text
    EXPECT_EQ(vermilion::moved_offset(moves, 29), 32u);
    EXPECT_EQ(vermilion::moved_offset(moves, 30), 32u);
    EXPECT_EQ(vermilion::moved_offset(moves, 40), 42u);
    EXPECT_EQ(vermilion::moved_offset({}, 7), 7u);
}

} // namespace
