// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Myers diff of numbered lines: the least script, the cap, the step budget and the
// cancel question, checked against a plain table of the longest common subsequence.

#include "core/diff_myers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using vermilion::LineNumber;
using vermilion::LineRange;
using vermilion::MatchRun;
using vermilion::MyersResult;
using vermilion::MyersStatus;
using vermilion::MyersWork;

using Lines = std::vector<LineNumber>;

// Pseudo-random numbers from a fixed seed: every run of the tests sees the same pairs.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    // A number from 0 up to but not including `limit`.
    std::uint32_t below(std::uint32_t limit) {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>((state_ >> 33) % limit);
    }

private:
    std::uint64_t state_;
};

LineRange whole(const Lines& lines) {
    return {0, lines.size()};
}

// `count` lines, each one of `alphabet` different numbers.
Lines random_lines(Random& random, std::size_t count, std::uint32_t alphabet) {
    Lines lines;
    for (std::size_t i = 0; i < count; ++i) {
        lines.push_back(random.below(alphabet));
    }
    return lines;
}

// A copy of `lines` with about `percent` of the lines replaced by numbers found nowhere else.
Lines edited_copy(const Lines& lines, Random& random, std::uint32_t percent, LineNumber first_new) {
    Lines copy = lines;
    for (LineNumber& line : copy) {
        if (random.below(100) < percent) {
            line = first_new++;
        }
    }
    return copy;
}

// A pair that takes more than two cancel intervals of steps: 1500 lines, half of them replaced.
void big_pair(Lines& a, Lines& b) {
    Random random(3);
    a = random_lines(random, 1500, 100000);
    b = edited_copy(a, random, 50, 200000);
}

// The least number of differing lines, from the textbook table of the longest common subsequence.
std::size_t least_distance(const Lines& a, const Lines& b) {
    std::vector<std::vector<std::size_t>> table(a.size() + 1,
                                                std::vector<std::size_t>(b.size() + 1, 0));
    for (std::size_t i = 1; i <= a.size(); ++i) {
        for (std::size_t j = 1; j <= b.size(); ++j) {
            table[i][j] = a[i - 1] == b[j - 1] ? table[i - 1][j - 1] + 1
                                               : std::max(table[i - 1][j], table[i][j - 1]);
        }
    }
    return a.size() + b.size() - 2 * table[a.size()][b.size()];
}

// The part of `lines` that `range` names.
Lines part(const Lines& lines, LineRange range) {
    return Lines(lines.begin() + static_cast<std::ptrdiff_t>(range.begin),
                 lines.begin() + static_cast<std::ptrdiff_t>(range.end));
}

// The runs as text: "a_begin,b_begin,length" for each, separated by spaces.
std::string runs_text(const MyersResult& result) {
    std::string text;
    for (const MatchRun& run : result.runs) {
        text += (text.empty() ? "" : " ") + std::to_string(run.a_begin) + "," +
                std::to_string(run.b_begin) + "," + std::to_string(run.length);
    }
    return text;
}

// Whether `result` is a proper answer for a[ar] and b[br]: Done; runs inside the ranges, in order,
// not empty, not touching, made of equal lines; `distance` the number of lines no run keeps.
::testing::AssertionResult is_proper(const Lines& a, LineRange ar, const Lines& b, LineRange br,
                                     const MyersResult& result) {
    if (result.status != MyersStatus::Done) {
        return ::testing::AssertionFailure() << "status " << static_cast<int>(result.status);
    }
    std::size_t a_next = ar.begin;
    std::size_t b_next = br.begin;
    std::size_t kept = 0;
    for (std::size_t r = 0; r < result.runs.size(); ++r) {
        const MatchRun& run = result.runs[r];
        if (run.length == 0) {
            return ::testing::AssertionFailure() << "run " << r << " is empty";
        }
        if (run.a_begin < a_next || run.b_begin < b_next) {
            return ::testing::AssertionFailure() << "run " << r << " overlaps or is out of order";
        }
        if (r > 0 && run.a_begin == a_next && run.b_begin == b_next) {
            return ::testing::AssertionFailure() << "run " << r << " touches the run before it";
        }
        if (run.a_begin + run.length > ar.end || run.b_begin + run.length > br.end) {
            return ::testing::AssertionFailure() << "run " << r << " ends outside its range";
        }
        for (std::size_t i = 0; i < run.length; ++i) {
            if (a[run.a_begin + i] != b[run.b_begin + i]) {
                return ::testing::AssertionFailure() << "run " << r << " holds unequal lines";
            }
        }
        a_next = run.a_begin + run.length;
        b_next = run.b_begin + run.length;
        kept += run.length;
    }
    const std::size_t expected = (ar.end - ar.begin) + (br.end - br.begin) - 2 * kept;
    if (result.distance != expected) {
        return ::testing::AssertionFailure()
               << "distance " << result.distance << ", the runs leave " << expected;
    }
    return ::testing::AssertionSuccess();
}

// The whole of both vectors, no cap, with the work counter of the caller.
MyersResult diff_all(const Lines& a, const Lines& b, MyersWork& work) {
    return vermilion::myers_diff(a, whole(a), b, whole(b), vermilion::kMyersNoCap, work);
}

// The whole of both vectors with a cap and a fresh work counter.
MyersResult diff_capped(const Lines& a, const Lines& b, std::size_t cap) {
    MyersWork work;
    return vermilion::myers_diff(a, whole(a), b, whole(b), cap, work);
}

// The steps that the whole of both vectors take.
std::uint64_t steps_of(const Lines& a, const Lines& b) {
    MyersWork work;
    diff_all(a, b, work);
    return work.used;
}

// A work counter whose question counts how often it is asked and answers `answer`.
MyersWork asking(int& asked, bool answer) {
    MyersWork work;
    work.cancelled = [&asked, answer] {
        ++asked;
        return answer;
    };
    return work;
}

TEST(MyersScript, IdenticalRangesAreOneRunAndCostOneStepEach) {
    const Lines a = {7, 8, 9, 10};
    MyersWork work;
    const MyersResult result = diff_all(a, a, work);
    EXPECT_TRUE(is_proper(a, whole(a), a, whole(a), result));
    EXPECT_EQ(runs_text(result), "0,0,4");
    EXPECT_EQ(result.distance, std::size_t{0});
    EXPECT_EQ(work.used, std::uint64_t{4});
}

TEST(MyersScript, EmptyRangesKeepNothingAndNeedNoStep) {
    const Lines none;
    const Lines some = {1, 2, 3};
    MyersWork work;
    MyersResult result = diff_all(none, none, work);
    EXPECT_TRUE(is_proper(none, whole(none), none, whole(none), result));
    EXPECT_EQ(result.distance, std::size_t{0});
    result = diff_all(none, some, work);
    EXPECT_TRUE(is_proper(none, whole(none), some, whole(some), result));
    EXPECT_EQ(result.distance, std::size_t{3});
    result = diff_all(some, none, work);
    EXPECT_TRUE(is_proper(some, whole(some), none, whole(none), result));
    EXPECT_EQ(result.distance, std::size_t{3});
    EXPECT_EQ(work.used, std::uint64_t{0});
}

TEST(MyersScript, AnInsertionInTheMiddleCostsThreeSteps) {
    // The common start is compared twice (one equal, one different), the common end once.
    const Lines a = {1, 2};
    const Lines b = {1, 9, 2};
    MyersWork work;
    const MyersResult result = diff_all(a, b, work);
    EXPECT_TRUE(is_proper(a, whole(a), b, whole(b), result));
    EXPECT_EQ(runs_text(result), "0,0,1 1,2,1");
    EXPECT_EQ(result.distance, std::size_t{1});
    EXPECT_EQ(work.used, std::uint64_t{3});
}

TEST(MyersScript, AReplacementIsOneDeletionAndOneInsertion) {
    // Start: two comparisons. End: two. The search of the one line left on each side: one
    // comparison forwards and one backwards in round 0, and none in round 1.
    const Lines a = {1, 2, 3};
    const Lines b = {1, 4, 3};
    MyersWork work;
    const MyersResult result = diff_all(a, b, work);
    EXPECT_TRUE(is_proper(a, whole(a), b, whole(b), result));
    EXPECT_EQ(runs_text(result), "0,0,1 2,2,1");
    EXPECT_EQ(result.distance, std::size_t{2});
    EXPECT_EQ(work.used, std::uint64_t{6});
}

TEST(MyersScript, MatchesTheLongestCommonSubsequenceOnManyRandomPairs) {
    Random random(20261127);
    const std::uint32_t alphabets[] = {2, 3, 4, 8, 30};
    for (int pair = 0; pair < 3000; ++pair) {
        const std::uint32_t alphabet = alphabets[pair % 5];
        const std::uint32_t most = pair % 10 == 0 ? 161 : 41; // every tenth pair is long
        const Lines a = random_lines(random, random.below(most), alphabet);
        const Lines b = pair % 4 == 0 ? edited_copy(a, random, 10, 1000)
                                      : random_lines(random, random.below(most), alphabet);
        MyersWork work;
        const MyersResult result = diff_all(a, b, work);
        ASSERT_TRUE(is_proper(a, whole(a), b, whole(b), result)) << "pair " << pair;
        ASSERT_EQ(result.distance, least_distance(a, b)) << "pair " << pair;
    }
}

TEST(MyersScript, RangesInsideLongerVectorsKeepTheirAbsolutePositions) {
    Random random(99);
    for (int pair = 0; pair < 500; ++pair) {
        // Lines outside the ranges are numbers (50 and up) that the ranges never hold.
        Lines a = random_lines(random, 30, 4);
        Lines b = random_lines(random, 30, 4);
        const LineRange ar{random.below(10), 10 + random.below(21)};
        const LineRange br{random.below(10), 10 + random.below(21)};
        for (std::size_t i = 0; i < 30; ++i) {
            if (i < ar.begin || i >= ar.end) {
                a[i] = 50 + static_cast<LineNumber>(i);
            }
            if (i < br.begin || i >= br.end) {
                b[i] = 50 + static_cast<LineNumber>(i);
            }
        }
        MyersWork work;
        const MyersResult result =
            vermilion::myers_diff(a, ar, b, br, vermilion::kMyersNoCap, work);
        ASSERT_TRUE(is_proper(a, ar, b, br, result)) << "pair " << pair;
        ASSERT_EQ(result.distance, least_distance(part(a, ar), part(b, br))) << "pair " << pair;
    }
}

TEST(MyersScript, ARangeOutsideItsVectorIsCutToIt) {
    const Lines a = {1, 2, 3};
    const Lines b = {1, 2, 3, 4};
    MyersWork work;
    MyersResult result = vermilion::myers_diff(a, {1, 99}, b, {5, 2}, vermilion::kMyersNoCap, work);
    ASSERT_EQ(result.status, MyersStatus::Done);
    EXPECT_TRUE(result.runs.empty()); // a[1, 3) against the empty b[2, 2)
    EXPECT_EQ(result.distance, std::size_t{2});
    result = vermilion::myers_diff(a, {0, 3}, b, {0, 400}, vermilion::kMyersNoCap, work);
    EXPECT_TRUE(is_proper(a, {0, 3}, b, {0, 4}, result));
    EXPECT_EQ(result.distance, std::size_t{1});
}

TEST(MyersScript, TheSameInputGivesTheSameScriptAndTheSameSteps) {
    Random random(5);
    const Lines a = random_lines(random, 60, 3);
    const Lines b = random_lines(random, 70, 3);
    MyersWork first;
    MyersWork second;
    EXPECT_EQ(runs_text(diff_all(a, b, first)), runs_text(diff_all(a, b, second)));
    EXPECT_EQ(first.used, second.used);
}

TEST(MyersScript, FewEditsInALongTextCostAboutItsLength) {
    Lines a;
    for (LineNumber i = 0; i < 100000; ++i) {
        a.push_back(i);
    }
    Lines b = a;
    b[30000] = 200000;
    b[50000] = 200001;
    b.erase(b.begin() + 70000);
    MyersWork work;
    const MyersResult result = diff_all(a, b, work);
    EXPECT_TRUE(is_proper(a, whole(a), b, whole(b), result));
    EXPECT_EQ(result.distance, std::size_t{5}); // two replaced lines, one deleted line
    EXPECT_EQ(result.runs.size(), std::size_t{4});
    EXPECT_LT(work.used, std::uint64_t{400000});
}

TEST(MyersCap, AcceptsExactlyTheLeastDistance) {
    Random random(42);
    for (int pair = 0; pair < 500; ++pair) {
        const Lines a = random_lines(random, random.below(30), 3);
        const Lines b = random_lines(random, random.below(30), 3);
        const std::size_t distance = least_distance(a, b);
        MyersResult result = diff_capped(a, b, distance);
        ASSERT_TRUE(is_proper(a, whole(a), b, whole(b), result)) << "pair " << pair;
        ASSERT_EQ(result.distance, distance) << "pair " << pair;
        if (distance > 0) {
            result = diff_capped(a, b, distance - 1);
            ASSERT_EQ(result.status, MyersStatus::TooManyDifferences) << "pair " << pair;
            EXPECT_TRUE(result.runs.empty());
            EXPECT_EQ(result.distance, std::size_t{0});
        }
    }
}

TEST(MyersCap, ALengthDifferenceOverTheCapStopsBeforeAnyStep) {
    const Lines a = {1, 1, 1, 1, 1, 1};
    const Lines b = {1, 1};
    MyersWork work;
    const MyersResult result = vermilion::myers_diff(a, whole(a), b, whole(b), 3, work);
    EXPECT_EQ(result.status, MyersStatus::TooManyDifferences);
    EXPECT_EQ(work.used, std::uint64_t{0});
    EXPECT_EQ(diff_capped(a, b, 4).status, MyersStatus::Done);
}

TEST(MyersBudget, StopsTheSearchExactlyAtItsLimit) {
    Lines a;
    Lines b;
    big_pair(a, b);
    const std::uint64_t needed = steps_of(a, b);
    ASSERT_GT(needed, std::uint64_t{1000});
    MyersWork enough;
    enough.limit = needed;
    const MyersResult done = diff_all(a, b, enough);
    EXPECT_TRUE(is_proper(a, whole(a), b, whole(b), done));
    EXPECT_EQ(enough.used, needed);
    MyersWork short_by_one;
    short_by_one.limit = needed - 1;
    const MyersResult stopped = diff_all(a, b, short_by_one);
    EXPECT_EQ(stopped.status, MyersStatus::BudgetUsedUp);
    EXPECT_TRUE(stopped.runs.empty());
    EXPECT_EQ(stopped.distance, std::size_t{0});
    EXPECT_EQ(short_by_one.used, needed - 1);
}

TEST(MyersBudget, IsSharedByEveryCallThatGetsTheSameWork) {
    Lines a;
    Lines b;
    big_pair(a, b);
    const std::uint64_t needed = steps_of(a, b);
    MyersWork work;
    work.limit = 2 * needed - 1;
    EXPECT_EQ(diff_all(a, b, work).status, MyersStatus::Done);
    EXPECT_EQ(work.used, needed);
    EXPECT_EQ(diff_all(a, b, work).status, MyersStatus::BudgetUsedUp);
    EXPECT_EQ(work.used, 2 * needed - 1);
}

TEST(MyersCancel, IsAskedAtEveryIntervalOfStepsAndStopsTheSearch) {
    Lines a;
    Lines b;
    big_pair(a, b);
    ASSERT_GT(steps_of(a, b), 2 * vermilion::kMyersCancelInterval);
    int asked = 0;
    MyersWork work = asking(asked, true);
    const MyersResult result = diff_all(a, b, work);
    EXPECT_EQ(result.status, MyersStatus::Cancelled);
    EXPECT_TRUE(result.runs.empty());
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(work.used, vermilion::kMyersCancelInterval);
}

TEST(MyersCancel, AnAnswerOfFalseChangesNothingAndASmallJobIsNeverAsked) {
    Lines a;
    Lines b;
    big_pair(a, b);
    MyersWork plain;
    const MyersResult expected = diff_all(a, b, plain);
    int asked = 0;
    MyersWork work = asking(asked, false);
    const MyersResult result = diff_all(a, b, work);
    EXPECT_TRUE(is_proper(a, whole(a), b, whole(b), result));
    EXPECT_EQ(result.distance, expected.distance);
    EXPECT_EQ(work.used, plain.used);
    // Asked before a step, when the steps taken so far are a positive multiple of the interval.
    EXPECT_EQ(static_cast<std::uint64_t>(asked),
              (plain.used - 1) / vermilion::kMyersCancelInterval);
    asked = 0;
    MyersWork small_work = asking(asked, true);
    EXPECT_EQ(diff_all({1, 2, 3}, {1, 5, 3}, small_work).status, MyersStatus::Done);
    EXPECT_EQ(asked, 0);
}

TEST(MyersCancel, IsAskedInTheMiddleOfOneLongRunOfEqualLinesToo) {
    Lines same;
    for (LineNumber i = 0; i < 3 * vermilion::kMyersCancelInterval + 5; ++i) {
        same.push_back(i);
    }
    int asked = 0;
    MyersWork work = asking(asked, false);
    const MyersResult result = diff_all(same, same, work);
    EXPECT_TRUE(is_proper(same, whole(same), same, whole(same), result));
    EXPECT_EQ(result.runs.size(), std::size_t{1});
    EXPECT_EQ(asked, 3);
    EXPECT_EQ(work.used, 3 * vermilion::kMyersCancelInterval + 5);
}

TEST(MyersCancel, ASpentBudgetComesBeforeTheQuestion) {
    Lines a;
    Lines b;
    big_pair(a, b);
    int asked = 0;
    MyersWork work = asking(asked, true);
    work.limit = vermilion::kMyersCancelInterval;
    EXPECT_EQ(diff_all(a, b, work).status, MyersStatus::BudgetUsedUp);
    EXPECT_EQ(asked, 0);
    EXPECT_EQ(work.used, vermilion::kMyersCancelInterval);
    MyersWork one_more = asking(asked, true);
    one_more.limit = vermilion::kMyersCancelInterval + 1;
    EXPECT_EQ(diff_all(a, b, one_more).status, MyersStatus::Cancelled);
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(one_more.used, vermilion::kMyersCancelInterval);
}

} // namespace
