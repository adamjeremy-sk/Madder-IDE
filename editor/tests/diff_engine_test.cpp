// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff engine: whole texts to blocks, the common ends, the anchors, the limit of one
// gap, the step limit and the cancel question, checked against a plain table of the longest
// common subsequence.

#include "core/diff_engine.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using vermilion::BlockKind;
using vermilion::DiffBlock;
using vermilion::DiffLimits;
using vermilion::DiffResult;
using vermilion::DiffStatus;

using Strings = std::vector<std::string>;

// A text from words: every word is one line, with its newline ("a b" gives "a\nb\n").
std::string text(std::string_view words) {
    std::string out;
    std::size_t pos = 0;
    while (pos < words.size()) {
        std::size_t space = words.find(' ', pos);
        if (space == std::string_view::npos) {
            space = words.size();
        }
        out += std::string(words.substr(pos, space - pos)) + "\n";
        pos = space + 1;
    }
    return out;
}

// The lines of a text, each with its newline (the last one may have none).
Strings lines_of(std::string_view s) {
    Strings lines;
    std::size_t pos = 0;
    while (pos < s.size()) {
        const std::size_t newline = s.find('\n', pos);
        const std::size_t end = newline == std::string_view::npos ? s.size() : newline + 1;
        lines.emplace_back(s.substr(pos, end - pos));
        pos = end;
    }
    return lines;
}

// Pseudo-random numbers from a fixed seed: every run of the tests sees the same texts.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint32_t below(std::uint32_t limit) {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>((state_ >> 33) % limit);
    }

private:
    std::uint64_t state_;
};

// A text of `count` random lines "t0" to "t<alphabet - 1>".
std::string random_text(Random& random, std::size_t count, std::uint32_t alphabet) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        out += "t" + std::to_string(random.below(alphabet)) + "\n";
    }
    return out;
}

// The length of the longest common subsequence of two lists of lines (the textbook table).
std::size_t common_length(const Strings& a, const Strings& b) {
    std::vector<std::vector<std::size_t>> table(a.size() + 1,
                                                std::vector<std::size_t>(b.size() + 1, 0));
    for (std::size_t i = 1; i <= a.size(); ++i) {
        for (std::size_t j = 1; j <= b.size(); ++j) {
            table[i][j] = a[i - 1] == b[j - 1] ? table[i - 1][j - 1] + 1
                                               : std::max(table[i - 1][j], table[i][j - 1]);
        }
    }
    return table[a.size()][b.size()];
}

// The lines that the Same blocks keep.
std::size_t kept_lines(const DiffResult& result) {
    std::size_t kept = 0;
    for (const DiffBlock& block : result.blocks) {
        kept += block.kind == BlockKind::Same ? block.a_end - block.a_begin : 0;
    }
    return kept;
}

// Whether `result` is a proper answer for a and b: Done, the blocks cover both texts once in
// order, none empty, none touching one of its own kind, a Same block holding equal lines and the
// `limited` flag only on Changed blocks.
::testing::AssertionResult is_proper(std::string_view a, std::string_view b,
                                     const DiffResult& result) {
    const Strings a_lines = lines_of(a);
    const Strings b_lines = lines_of(b);
    if (result.status != DiffStatus::Done) {
        return ::testing::AssertionFailure() << "status " << static_cast<int>(result.status);
    }
    if (result.a_lines != a_lines.size() || result.b_lines != b_lines.size()) {
        return ::testing::AssertionFailure()
               << "line counts " << result.a_lines << ", " << result.b_lines;
    }
    std::size_t a_at = 0;
    std::size_t b_at = 0;
    for (std::size_t r = 0; r < result.blocks.size(); ++r) {
        const DiffBlock& block = result.blocks[r];
        const std::string where = "block " + std::to_string(r);
        if (block.a_begin != a_at || block.b_begin != b_at) {
            return ::testing::AssertionFailure() << where << " does not follow the one before";
        }
        if (block.a_begin == block.a_end && block.b_begin == block.b_end) {
            return ::testing::AssertionFailure() << where << " is empty";
        }
        if (r > 0 && result.blocks[r - 1].kind == block.kind) {
            return ::testing::AssertionFailure() << where << " touches a block of its kind";
        }
        if (block.kind == BlockKind::Same) {
            if (block.limited || block.a_end - block.a_begin != block.b_end - block.b_begin) {
                return ::testing::AssertionFailure() << where << " is a bad Same block";
            }
            for (std::size_t i = block.a_begin; i < block.a_end; ++i) {
                if (a_lines.at(i) != b_lines.at(i - block.a_begin + block.b_begin)) {
                    return ::testing::AssertionFailure() << where << " holds unequal lines";
                }
            }
        }
        a_at = block.a_end;
        b_at = block.b_end;
    }
    if (a_at != a_lines.size() || b_at != b_lines.size()) {
        return ::testing::AssertionFailure() << "the blocks end at " << a_at << ", " << b_at;
    }
    return ::testing::AssertionSuccess();
}

// The blocks as text: "S a0 a1 b0 b1" for Same and "C a0 a1 b0 b1" for Changed ("L" when
// limited), separated by semicolons.
std::string blocks_text(const DiffResult& result) {
    std::string out;
    for (const DiffBlock& block : result.blocks) {
        out += out.empty() ? "" : "; ";
        out += block.kind == BlockKind::Same ? "S" : (block.limited ? "L" : "C");
        for (const std::size_t n : {block.a_begin, block.a_end, block.b_begin, block.b_end}) {
            out += " " + std::to_string(n);
        }
    }
    return out;
}

DiffResult compare(std::string_view a, std::string_view b, const DiffLimits& limits = {}) {
    return vermilion::diff_texts(a, b, limits, {});
}

// A question that counts how often it is asked and says yes from its `yes_from`-th time on (0 means
// never).
std::function<bool()> asking(int& asked, int yes_from) {
    return [&asked, yes_from] {
        ++asked;
        return yes_from > 0 && asked >= yes_from;
    };
}

// Eight stretches of lines that differ, each between two lines found once on both sides. The
// stretch lines come from two words, so none of them is an anchor.
void stretches(std::string& a, std::string& b) {
    Random random(11);
    for (int i = 0; i < 8; ++i) {
        const std::string mark = "mark" + std::to_string(i) + "\n";
        a += mark + random_text(random, 40, 2);
        b += mark + random_text(random, 40, 2);
    }
}

TEST(DiffEngine, IdenticalTextsAreOneSameBlockAndAskNoQuestion) {
    const std::string same = text("a b c");
    int asked = 0;
    const DiffResult result = vermilion::diff_texts(same, same, {}, asking(asked, 1));
    EXPECT_EQ(result.status, DiffStatus::Done);
    EXPECT_TRUE(result.identical);
    EXPECT_EQ(blocks_text(result), "S 0 3 0 3");
    EXPECT_EQ(result.a_lines, std::size_t{3});
    EXPECT_EQ(result.steps, std::uint64_t{0});
    EXPECT_EQ(asked, 0);
}

TEST(DiffEngine, EmptyTextsHaveNoLinesAndOneEmptySideIsOneChangedBlock) {
    DiffResult result = compare("", "");
    EXPECT_TRUE(result.identical);
    EXPECT_TRUE(result.blocks.empty());
    EXPECT_EQ(result.a_lines, std::size_t{0});
    const std::string some = text("a b");
    result = compare("", some);
    EXPECT_FALSE(result.identical);
    EXPECT_EQ(blocks_text(result), "C 0 0 0 2");
    result = compare(some, "");
    EXPECT_EQ(blocks_text(result), "C 0 2 0 0");
    EXPECT_TRUE(is_proper(some, "", result));
}

TEST(DiffEngine, AFinalLineWithoutANewlineIsNotTheSameLine) {
    DiffResult result = compare("a\nb", "a\nb\n");
    EXPECT_EQ(blocks_text(result), "S 0 1 0 1; C 1 2 1 2");
    EXPECT_EQ(result.a_lines, std::size_t{2});
    result = compare("a\r\nb\n", "a\nb\n");
    EXPECT_EQ(blocks_text(result), "C 0 1 0 1; S 1 2 1 2");
}

TEST(DiffEngine, AReplacedLineAnInsertionAndADeletion) {
    EXPECT_EQ(blocks_text(compare(text("x y z"), text("x q z"))),
              "S 0 1 0 1; C 1 2 1 2; S 2 3 2 3");
    EXPECT_EQ(blocks_text(compare(text("1 2 3"), text("1 2 new 3"))),
              "S 0 2 0 2; C 2 2 2 3; S 2 3 3 4");
    EXPECT_EQ(blocks_text(compare(text("1 2 old 3"), text("1 2 3"))),
              "S 0 2 0 2; C 2 3 2 2; S 3 4 2 3");
}

TEST(DiffEngine, AMovedLineIsDeletedAndInsertedAgain) {
    // All four lines are anchors; the chain keeps A, C and D (the first longest one).
    const DiffResult result = compare(text("A B C D"), text("A C B D"));
    EXPECT_EQ(blocks_text(result), "S 0 1 0 1; C 1 2 1 1; S 2 3 1 2; C 3 3 2 3; S 3 4 3 4");
}

TEST(DiffEngine, TheLongestChainOfAnchorsDecides) {
    // The chain A B C D beats the single line E that moved from the end to the start.
    const DiffResult result = compare(text("A B C D E"), text("E A B C D"));
    EXPECT_EQ(blocks_text(result), "C 0 0 0 1; S 0 4 1 5; C 4 5 5 5");
}

TEST(DiffEngine, StretchesBetweenAnchorsAreSearchedOneByOne) {
    std::string a;
    std::string b;
    stretches(a, b);
    const DiffResult result = compare(a, b);
    EXPECT_TRUE(is_proper(a, b, result));
    EXPECT_EQ(result.a_lines, std::size_t{8 * 41});
    EXPECT_GT(kept_lines(result), std::size_t{8}); // the eight marks and more
}

TEST(DiffEngine, ManyEditsInALongTextCostOneSmallSearchEach) {
    std::string a;
    std::string b;
    for (int i = 0; i < 20000; ++i) {
        a += "L" + std::to_string(i) + "\n";
        b += (i % 100 == 50 ? "M" : "L") + std::to_string(i) + "\n";
    }
    const DiffResult result = compare(a, b);
    EXPECT_TRUE(is_proper(a, b, result));
    EXPECT_EQ(kept_lines(result), std::size_t{20000 - 200});
    EXPECT_EQ(result.steps, std::uint64_t{200 * 4}); // one line against one: four steps
}

TEST(DiffEngine, TheSameInputGivesTheSameBlocksAndSteps) {
    Random random(5);
    const std::string a = random_text(random, 300, 3);
    const std::string b = random_text(random, 280, 3);
    const DiffResult first = compare(a, b);
    const DiffResult second = compare(a, b);
    EXPECT_EQ(blocks_text(first), blocks_text(second));
    EXPECT_EQ(first.steps, second.steps);
}

TEST(DiffEngine, KeepsAsMuchAsTheLongestCommonSubsequenceOnManyRandomPairs) {
    Random random(20261128);
    const std::uint32_t alphabets[] = {2, 3, 5, 12, 60};
    std::size_t exact = 0;
    for (int pair = 0; pair < 2000; ++pair) {
        const std::uint32_t most = pair % 10 == 0 ? 121 : 31;
        const std::string a = random_text(random, random.below(most), alphabets[pair % 5]);
        const std::string b = random_text(random, random.below(most), alphabets[pair % 5]);
        const DiffResult result = compare(a, b);
        ASSERT_TRUE(is_proper(a, b, result)) << "pair " << pair;
        const std::size_t best = common_length(lines_of(a), lines_of(b));
        ASSERT_LE(kept_lines(result), best) << "pair " << pair;
        ASSERT_LE(best - kept_lines(result), std::size_t{6}) << "pair " << pair;
        exact += kept_lines(result) == best ? 1 : 0;
    }
    EXPECT_GE(exact, std::size_t{1800}); // anchors may keep a little less than the most possible
}

TEST(DiffEngine, AGapOverTheCapIsOneLimitedBlockAndTheRestStaysExact) {
    // Between the marks s1 and s2 three lines are replaced (six differing lines); after s2 one.
    const std::string a = text("s1 x x x s2 x y s3");
    const std::string b = text("s1 y y y s2 x s3");
    DiffLimits limits;
    limits.gap_cap = 4;
    DiffResult result = compare(a, b, limits);
    EXPECT_TRUE(is_proper(a, b, result));
    EXPECT_EQ(blocks_text(result), "S 0 1 0 1; L 1 4 1 4; S 4 6 4 6; C 6 7 6 6; S 7 8 6 7");
    result = compare(a, b);
    EXPECT_EQ(blocks_text(result), "S 0 1 0 1; C 1 4 1 4; S 4 6 4 6; C 6 7 6 6; S 7 8 6 7");
}

TEST(DiffEngine, ACapOfZeroLimitsEveryGapThatDiffers) {
    DiffLimits limits;
    limits.gap_cap = 0;
    const DiffResult result = compare(text("s1 x s2 y s3"), text("s1 z s2 y s3"), limits);
    EXPECT_EQ(blocks_text(result), "S 0 1 0 1; L 1 2 1 2; S 2 5 2 5");
}

TEST(DiffEngine, WhenTheStepLimitIsUsedUpTheGapsStillToDoAreLimitedBlocks) {
    std::string a;
    std::string b;
    stretches(a, b);
    const DiffResult all = compare(a, b);
    ASSERT_GT(all.steps, std::uint64_t{100});
    for (const DiffBlock& block : all.blocks) {
        EXPECT_FALSE(block.limited);
    }
    DiffLimits limits;
    limits.step_limit = all.steps;
    EXPECT_EQ(blocks_text(compare(a, b, limits)), blocks_text(all));
    limits.step_limit = all.steps - 1;
    const DiffResult cut = compare(a, b, limits);
    EXPECT_TRUE(is_proper(a, b, cut));
    EXPECT_EQ(cut.steps, all.steps - 1);
    ASSERT_FALSE(cut.blocks.empty());
    EXPECT_TRUE(cut.blocks.back().limited || cut.blocks[cut.blocks.size() - 2].limited);
    std::size_t first_limited = cut.blocks.size();
    for (std::size_t i = 0; i < cut.blocks.size(); ++i) {
        first_limited = cut.blocks[i].limited ? std::min(first_limited, i) : first_limited;
    }
    ASSERT_LT(first_limited, cut.blocks.size());
    EXPECT_GT(first_limited, std::size_t{4}); // the first gaps were still searched
    limits.step_limit = 0;
    const DiffResult none = compare(a, b, limits);
    EXPECT_EQ(none.steps, std::uint64_t{0});
    EXPECT_TRUE(is_proper(a, b, none));
}

TEST(DiffEngine, TheCancelQuestionIsAskedOnceBeforeTheNumberingAndAYesStopsTheJob) {
    int asked = 0;
    const DiffResult result =
        vermilion::diff_texts(text("a b c"), text("a x c"), {}, asking(asked, 1));
    EXPECT_EQ(result.status, DiffStatus::Cancelled);
    EXPECT_TRUE(result.blocks.empty());
    EXPECT_EQ(asked, 1);
    asked = 0;
    EXPECT_EQ(vermilion::diff_texts(text("a b c"), text("a x c"), {}, asking(asked, 0)).status,
              DiffStatus::Done);
    EXPECT_EQ(asked, 1);
}

TEST(DiffEngine, TheNumberingAsksOnceForEveryBatchOfLines) {
    Random random(8);
    std::string a = random_text(random, 5000, 100000);
    std::string b = a;
    b[0] = 'Z';
    int asked = 0;
    const DiffResult result = vermilion::diff_texts(a, b, {}, asking(asked, 0));
    EXPECT_TRUE(is_proper(a, b, result));
    // Once before, and once for every 4096 lines of the 10,000 numbered ones.
    EXPECT_EQ(asked, 1 + 10000 / static_cast<int>(vermilion::kDiffCancelLines));
}

TEST(DiffEngine, TheMyersStepsAskToo) {
    std::string a;
    std::string b;
    for (int i = 0; i < 600; ++i) {
        a += "a" + std::to_string(i) + "\n";
        b += "b" + std::to_string(i) + "\n";
    }
    int asked = 0;
    const DiffResult result = vermilion::diff_texts(a, b, {}, asking(asked, 2));
    EXPECT_EQ(result.status, DiffStatus::Cancelled);
    EXPECT_TRUE(result.blocks.empty());
    EXPECT_EQ(asked, 2);
    EXPECT_EQ(result.steps, vermilion::kMyersCancelInterval);
}

TEST(DiffEngine, TheNumberingAsksExactlyAtTheBatchBoundary) {
    const std::size_t half = vermilion::kDiffCancelLines / 2;
    auto repeated = [](std::size_t n) {
        std::string s;
        for (std::size_t i = 0; i < n; ++i) {
            s += "x\n";
        }
        return s;
    };
    const std::string a = repeated(half);
    std::string b = repeated(half);
    b[0] = 'y'; // not identical; the same total line count as a
    int asked = 0;
    EXPECT_EQ(vermilion::diff_texts(a, b, {}, asking(asked, 0)).status, DiffStatus::Done);
    EXPECT_EQ(asked, 2); // once before the numbering, once exactly at kDiffCancelLines lines
    const std::string a_short = repeated(half - 1); // one line short of the batch, combined
    asked = 0;
    EXPECT_EQ(vermilion::diff_texts(a_short, b, {}, asking(asked, 0)).status, DiffStatus::Done);
    EXPECT_EQ(asked, 1); // the batch question is never reached
}

TEST(DiffEngine, APureInsertionOrDeletionIsNeverLimitedEvenWithACapOfZero) {
    // S1 and S2 are anchors inside the middle (AAA/BBB and ZZZ/YYY keep the common start and end
    // empty); the gap before S2 is a pure insertion of "ins" on the b side alone.
    const std::string a = text("AAA S1 S2 ZZZ");
    const std::string b = text("BBB S1 ins S2 YYY");
    DiffLimits limits;
    limits.gap_cap = 0;
    const DiffResult result = compare(a, b, limits);
    EXPECT_TRUE(is_proper(a, b, result));
    EXPECT_EQ(blocks_text(result), "L 0 1 0 1; S 1 2 1 2; C 2 2 2 3; S 2 3 3 4; L 3 4 4 5");
}

TEST(DiffEngine, ACancelInOneGapStopsTheWholeChainOfAnchors) {
    // Two large, wholly unrelated stretches split by one anchor; the first stretch alone crosses
    // a cancel interval, so the second must never be searched.
    std::string a;
    std::string b;
    for (int i = 0; i < 600; ++i) {
        a += "a" + std::to_string(i) + "\n";
        b += "b" + std::to_string(i) + "\n";
    }
    a += "anchor\n";
    b += "anchor\n";
    for (int i = 0; i < 600; ++i) {
        a += "c" + std::to_string(i) + "\n";
        b += "d" + std::to_string(i) + "\n";
    }
    int asked = 0;
    const DiffResult result = vermilion::diff_texts(a, b, {}, asking(asked, 2));
    EXPECT_EQ(result.status, DiffStatus::Cancelled);
    EXPECT_TRUE(result.blocks.empty());
    EXPECT_EQ(asked, 2); // the first stretch's search is cancelled; the second is never entered
    EXPECT_EQ(result.steps, vermilion::kMyersCancelInterval);
}

} // namespace
