// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the start-up timing: field 22 of /proc/<pid>/stat, the milliseconds since a start,
// this process's age, the start-up lines and the switch that turns the warm-ups off.

#include "core/start_timing.h"

#include <glib.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>

namespace {

using vermilion::ms_since_start;
using vermilion::parse_start_ticks;

constexpr std::uint64_t kLargest = std::numeric_limits<std::uint64_t>::max();
constexpr std::int64_t kLatest = std::numeric_limits<std::int64_t>::max();

// A line shaped like /proc/<pid>/stat: the process ID, the name in brackets, fields 3 to 21, then
// `start` as field 22 and the fields after it.
std::string stat_line(const std::string& name, const std::string& start) {
    return "4242 (" + name + ") S 1 4242 4242 0 -1 4194560 120 0 0 0 3 1 0 0 20 0 1 0 " + start +
           " 12345678 2048 18446744073709551615 1 1 0 0 0 0 0 0 0 0 0 0 0 0 0 17 3 0 0 0 0 0\n";
}

// The same line with only fields 3 to 21 after the name.
std::string short_line(const std::string& name) {
    return "4242 (" + name + ") S 1 4242 4242 0 -1 4194560 120 0 0 0 3 1 0 0 20 0 1 0\n";
}

TEST(ParseStartTicks, ReadsField22OfATypicalLine) {
    EXPECT_EQ(parse_start_ticks(stat_line("vermilion", "98765")),
              std::optional<std::uint64_t>(98765));
    EXPECT_EQ(parse_start_ticks(stat_line("vermilion", "0")), std::optional<std::uint64_t>(0));
    EXPECT_EQ(parse_start_ticks(stat_line("vermilion", "007")), std::optional<std::uint64_t>(7));
}

TEST(ParseStartTicks, FieldsAreCountedFromTheLastBracketOfTheName) {
    for (const std::string name : {"my editor", "a) b", "(x)", ") ) )", "x) S 1 2 3 4 5", ""}) {
        EXPECT_EQ(parse_start_ticks(stat_line(name, "98765")), std::optional<std::uint64_t>(98765))
            << "name: " << name;
    }
}

TEST(ParseStartTicks, SpacesAndNewlinesSeparateTheWords) {
    std::string doubled;
    for (const char c : stat_line("vermilion", "98765")) {
        doubled += c;
        if (c == ' ') {
            doubled += ' ';
        }
    }
    EXPECT_EQ(parse_start_ticks(doubled), std::optional<std::uint64_t>(98765));
    std::string lines = stat_line("vermilion", "98765");
    for (std::size_t i = lines.find(')'); i < lines.size(); ++i) {
        if (lines[i] == ' ') {
            lines[i] = '\n';
        }
    }
    EXPECT_EQ(parse_start_ticks(lines), std::optional<std::uint64_t>(98765));
}

TEST(ParseStartTicks, ALineThatEndsWithField22StillGivesIt) {
    const std::string line = short_line("vermilion");
    EXPECT_EQ(parse_start_ticks(line.substr(0, line.size() - 1) + " 555"),
              std::optional<std::uint64_t>(555));
    EXPECT_EQ(parse_start_ticks(line.substr(0, line.size() - 1) + " 555\n"),
              std::optional<std::uint64_t>(555));
}

TEST(ParseStartTicks, TooFewFieldsOrNoBracketGiveNothing) {
    EXPECT_FALSE(parse_start_ticks(short_line("vermilion")).has_value());
    EXPECT_FALSE(parse_start_ticks(short_line("a b c d e f g h i j k l m n")).has_value());
    EXPECT_FALSE(parse_start_ticks("4242 (vermilion S 1 4242 4242 0 -1 4194560 120 0 0 0 3 1 0 0 "
                                   "20 0 1 0 98765 1 2 3\n")
                     .has_value());
    EXPECT_FALSE(parse_start_ticks("").has_value());
    EXPECT_FALSE(parse_start_ticks(")").has_value());
}

TEST(ParseStartTicks, Field22MustBeDigitsOnly) {
    for (const std::string start : {"12a", "-5", "+5", "-", "+", "/", "0x10", "1.5", "5\t"}) {
        EXPECT_FALSE(parse_start_ticks(stat_line("vermilion", start)).has_value())
            << "start: " << start;
    }
}

TEST(ParseStartTicks, TheLargest64BitNumberFitsAndOneMoreDoesNot) {
    EXPECT_EQ(parse_start_ticks(stat_line("vermilion", "18446744073709551615")),
              std::optional<std::uint64_t>(kLargest));
    EXPECT_FALSE(parse_start_ticks(stat_line("vermilion", "18446744073709551616")).has_value());
    EXPECT_FALSE(parse_start_ticks(stat_line("vermilion", "99999999999999999999999")).has_value());
}

TEST(MsSinceStart, CountsWholeMillisecondsFromTheStart) {
    EXPECT_EQ(ms_since_start(100, 100, 2000000), std::optional<std::int64_t>(1000));
    EXPECT_EQ(ms_since_start(100, 100, 2000999), std::optional<std::int64_t>(1000));
    EXPECT_EQ(ms_since_start(100, 100, 2001000), std::optional<std::int64_t>(1001));
    EXPECT_EQ(ms_since_start(1, 250, 1000000), std::optional<std::int64_t>(996));
    EXPECT_EQ(ms_since_start(150, 100, 1500000), std::optional<std::int64_t>(0));
    EXPECT_EQ(ms_since_start(0, 100, 0), std::optional<std::int64_t>(0));
}

TEST(MsSinceStart, LargeValuesDoNotOverflow) {
    EXPECT_EQ(ms_since_start(9000000000000, 100, 90000000000005000),
              std::optional<std::int64_t>(5));
    EXPECT_EQ(ms_since_start(0, 100, kLatest), std::optional<std::int64_t>(kLatest / 1000));
    EXPECT_FALSE(ms_since_start(kLargest, 100, kLatest).has_value());
    EXPECT_FALSE(ms_since_start(kLargest, 1, kLatest).has_value());
    EXPECT_FALSE(ms_since_start(kLargest, 1000000, kLatest).has_value());
    // 18,446,744,073,710 seconds are just over 2 to the 64th microseconds: a sum that wrapped
    // round would come out as 448,384 microseconds, before "now".
    EXPECT_FALSE(ms_since_start(18446744073710, 1, 1000000).has_value());
}

TEST(MsSinceStart, NothingWhenTheStartComesAfterNow) {
    EXPECT_FALSE(ms_since_start(101, 100, 1000000).has_value());
    EXPECT_FALSE(ms_since_start(1, 1000000, 0).has_value());
    EXPECT_FALSE(ms_since_start(0, 100, -1).has_value());
}

TEST(MsSinceStart, NothingForTicksPerSecondOutsideOneToAMillion) {
    EXPECT_FALSE(ms_since_start(1, 0, 1000000).has_value());
    EXPECT_FALSE(ms_since_start(1, -100, 1000000).has_value());
    EXPECT_FALSE(ms_since_start(1, 1000001, 1000000).has_value());
    EXPECT_EQ(ms_since_start(1, 1, 3000000), std::optional<std::int64_t>(2000));
    EXPECT_EQ(ms_since_start(1, 1000000, 2001), std::optional<std::int64_t>(2));
}

TEST(ProcessAge, IsKnownAndFollowsTheClock) {
    const std::optional<std::int64_t> before = vermilion::process_age_ms();
    ASSERT_TRUE(before.has_value());
    EXPECT_GE(*before, 0);
    EXPECT_LT(*before, 10 * 60 * 1000); // this test program started moments ago
    g_usleep(60 * 1000);
    const std::optional<std::int64_t> after = vermilion::process_age_ms();
    ASSERT_TRUE(after.has_value());
    EXPECT_GE(*after - *before, 50);
    EXPECT_LT(*after - *before, 5000);
}

TEST(StartLine, NamesTheMomentAndItsAge) {
    EXPECT_EQ(vermilion::start_line("first frame", 210), "Start: first frame at 210 ms");
    EXPECT_EQ(vermilion::start_line("idle", 0), "Start: idle at 0 ms");
    EXPECT_EQ(vermilion::start_line("manual ready", 123456), "Start: manual ready at 123456 ms");
    EXPECT_EQ(vermilion::start_line("manual ready", std::nullopt),
              "Start: manual ready at an unknown time");
}

TEST(WarmupsOff, AnyValueButNoneEmptyAndZero) {
    EXPECT_STREQ(vermilion::kNoWarmupsVariable, "VERMILION_NO_WARMUPS");
    EXPECT_FALSE(vermilion::warmups_off(nullptr));
    EXPECT_FALSE(vermilion::warmups_off(""));
    EXPECT_FALSE(vermilion::warmups_off("0"));
    EXPECT_TRUE(vermilion::warmups_off("1"));
    EXPECT_TRUE(vermilion::warmups_off("yes"));
    EXPECT_TRUE(vermilion::warmups_off("00"));
}

} // namespace
