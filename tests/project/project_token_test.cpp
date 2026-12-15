// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for a project's secret number: its sources, its form, and no number without random bytes.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <optional>
#include <string>

#include "core/hash_key.h"
#include "project/project_token.h"

namespace {

bool give_bytes(unsigned char* out, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = static_cast<unsigned char>(i * 17);
    }
    return true;
}

bool give_ones(unsigned char* out, std::size_t size) {
    std::memset(out, 0x11, size);
    return true;
}

bool fail(unsigned char* out, std::size_t size) {
    std::memset(out, 0xff, size);
    return false;
}

TEST(ProjectTokenTest, TheKernelsBytesComeFirst) {
    EXPECT_EQ(vermilion::make_project_token({give_bytes, give_ones}),
              "00112233445566778899aabbccddeeff");
    EXPECT_EQ(vermilion::make_project_token({fail, give_ones}), std::string(32, '1'));
    EXPECT_EQ(vermilion::make_project_token({nullptr, give_ones}), std::string(32, '1'));
}

TEST(ProjectTokenTest, WithoutRandomBytesThereIsNoNumber) {
    EXPECT_EQ(vermilion::make_project_token({fail, fail}), std::nullopt);
    EXPECT_EQ(vermilion::make_project_token({nullptr, nullptr}), std::nullopt);
}

TEST(ProjectTokenTest, TheSystemGivesADifferentNumberEachTime) {
    const auto first = vermilion::make_project_token(vermilion::system_key_sources());
    const auto second = vermilion::make_project_token(vermilion::system_key_sources());
    ASSERT_TRUE(first.has_value() && second.has_value());
    EXPECT_TRUE(vermilion::is_project_token(*first));
    EXPECT_NE(*first, *second);
}

TEST(ProjectTokenTest, TheFormOfANumber) {
    EXPECT_TRUE(vermilion::is_project_token("0123456789abcdef0123456789abcdef"));
    for (const char* bad :
         {"", "0123456789abcdef0123456789abcde", "0123456789abcdef0123456789abcdef0",
          "0123456789ABCDEF0123456789ABCDEF", "0123456789abcdef0123456789abcdeg"}) {
        EXPECT_FALSE(vermilion::is_project_token(bad)) << bad;
    }
}

} // namespace
