// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the lines of a file's open: whole milliseconds, the check line and the load line.

#include "core/open_timing.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>

namespace {

using vermilion::LoadTimes;
using vermilion::opened_line;
using vermilion::whole_ms;

constexpr std::int64_t kLatest = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kEarliest = std::numeric_limits<std::int64_t>::min();

LoadTimes times(std::int64_t started_us, std::int64_t read_us, std::int64_t language_us) {
    LoadTimes result;
    result.started_us = started_us;
    result.read_us = read_us;
    result.language_us = language_us;
    return result;
}

TEST(WholeMs, RoundsDown) {
    EXPECT_EQ(whole_ms(0), 0);
    EXPECT_EQ(whole_ms(999), 0);
    EXPECT_EQ(whole_ms(1000), 1);
    EXPECT_EQ(whole_ms(1999), 1);
    EXPECT_EQ(whole_ms(52000), 52);
    EXPECT_EQ(whole_ms(kLatest), kLatest / 1000);
}

TEST(WholeMs, NegativeTimesAreZero) {
    EXPECT_EQ(whole_ms(-1), 0);
    EXPECT_EQ(whole_ms(-1000), 0);
    EXPECT_EQ(whole_ms(-5500), 0);
    EXPECT_EQ(whole_ms(kEarliest), 0);
}

TEST(CheckedLine, NamesTheFileAndTheCheck) {
    EXPECT_EQ(vermilion::checked_line("main.cpp", 3400), "Open: main.cpp checked in 3 ms");
    EXPECT_EQ(vermilion::checked_line("my notes.txt", 0), "Open: my notes.txt checked in 0 ms");
    EXPECT_EQ(vermilion::checked_line("big.log", 1234567), "Open: big.log checked in 1234 ms");
    EXPECT_EQ(vermilion::checked_line("odd", -2000), "Open: odd checked in 0 ms");
}

TEST(OpenedLine, NamesTheFileItsLanguageAndEachPart) {
    EXPECT_EQ(opened_line("main.cpp", "C++", times(1000000, 12400, 31999), 1052999),
              "Open: main.cpp (C++) read in 12 ms, language in 31 ms, shown at 52 ms");
    EXPECT_EQ(opened_line("notes.txt", "Plain Text", times(5000, 800, 20), 7000),
              "Open: notes.txt (Plain Text) read in 0 ms, language in 0 ms, shown at 2 ms");
}

TEST(OpenedLine, ShownIsCountedFromTheStartOfTheLoad) {
    EXPECT_EQ(opened_line("a.py", "Python 3", times(2000000, 1000, 1000), 2000000),
              "Open: a.py (Python 3) read in 1 ms, language in 1 ms, shown at 0 ms");
    EXPECT_EQ(opened_line("a.py", "Python 3", times(2000000, 1000, 1000), 2999999),
              "Open: a.py (Python 3) read in 1 ms, language in 1 ms, shown at 999 ms");
    EXPECT_EQ(opened_line("a.py", "Python 3", times(0, 0, 0), kLatest),
              "Open: a.py (Python 3) read in 0 ms, language in 0 ms, shown at " +
                  std::to_string(kLatest / 1000) + " ms");
}

TEST(OpenedLine, AFrameBeforeTheStartOrANegativeStartIsShownAtZero) {
    EXPECT_EQ(opened_line("a.md", "Markdown", times(2000000, 3000, 4000), 1999999),
              "Open: a.md (Markdown) read in 3 ms, language in 4 ms, shown at 0 ms");
    EXPECT_EQ(opened_line("a.md", "Markdown", times(-1, 3000, 4000), 5000),
              "Open: a.md (Markdown) read in 3 ms, language in 4 ms, shown at 0 ms");
    EXPECT_EQ(opened_line("a.md", "Markdown", times(kEarliest, 3000, 4000), 1000000),
              "Open: a.md (Markdown) read in 3 ms, language in 4 ms, shown at 0 ms");
}

TEST(OpenedLine, NegativePartsAreZero) {
    EXPECT_EQ(opened_line("b.c", "C", times(100, -5000, -1), 2100),
              "Open: b.c (C) read in 0 ms, language in 0 ms, shown at 2 ms");
}

TEST(LoadTimes, StartAtZero) {
    const LoadTimes none;
    EXPECT_EQ(none.started_us, 0);
    EXPECT_EQ(none.read_us, 0);
    EXPECT_EQ(none.language_us, 0);
}

} // namespace
