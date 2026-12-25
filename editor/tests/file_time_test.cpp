// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for file_time_us(): ordinary times to the microsecond, and times whose microseconds would
// not fit in 64 bits (LB-30).

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>

#include "core/file_stamp.h"

namespace {

using vermilion::file_time_us;

constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

// Worked out by the compiler, which refuses an overflow.
static_assert(file_time_us(kMax, 999999) == 9000000000000999999);
static_assert(file_time_us(kMin, 0) == -9000000000000000000);

TEST(FileTime, OrdinaryTimesAreExact) {
    EXPECT_EQ(file_time_us(0, 0), 0);
    EXPECT_EQ(file_time_us(1797033600, 123456), std::int64_t{1797033600123456});
    EXPECT_EQ(file_time_us(-1, 250000), -750000);
    EXPECT_EQ(file_time_us(253402300800, 1), std::int64_t{253402300800000001}); // the year 10000
}

TEST(FileTime, ImpossibleTimesStopAtTheLimit) {
    EXPECT_EQ(file_time_us(9000000000000, 5), std::int64_t{9000000000000000005});
    EXPECT_EQ(file_time_us(9000000000001, 5), std::int64_t{9000000000000000005});
    EXPECT_EQ(file_time_us(kMax, 5), std::int64_t{9000000000000000005});
    EXPECT_EQ(file_time_us(-9000000000000, 0), std::int64_t{-9000000000000000000});
    EXPECT_EQ(file_time_us(-9000000000001, 0), std::int64_t{-9000000000000000000});
    EXPECT_EQ(file_time_us(kMin, 0), std::int64_t{-9000000000000000000});
}

} // namespace
