// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the recovery key, made from given bytes and from the system's, shown and read back as
// typed, and of the password's rule.

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "project/container_name.h"
#include "project/recovery_key.h"

namespace {

using vermilion::KeySources;
using vermilion::make_recovery_key;
using vermilion::read_recovery_key;

// The bytes 0, 1, 2 and so on, encoded by Python's base64.b32encode, its alphabet then made
// Crockford's.
const std::string kCounted = "000G40R40M30E209185GR38E1W8124GK2GAHC5RR";
const std::string kCountedShown = "000G4-0R40M-30E20-9185G-R38E1-W8124-GK2GA-HC5RR";

bool counting(unsigned char* out, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = static_cast<unsigned char>(i);
    }
    return true;
}

// The highest bit of the first byte and the lowest of the last.
bool ends(unsigned char* out, std::size_t size) {
    std::memset(out, 0, size);
    out[0] = 0x80;
    out[size - 1] = 0x01;
    return true;
}

bool fails(unsigned char*, std::size_t) {
    return false;
}

TEST(RecoveryKey, TheAlphabetIsCrockfordsBase32) {
    EXPECT_EQ(vermilion::kRecoveryKeyAlphabet.size(), 32u);
    EXPECT_EQ(vermilion::kRecoveryKeyAlphabet.find_first_of("ILOU"), std::string_view::npos);
    EXPECT_EQ(vermilion::kRecoveryKeyBytes * 8, vermilion::kRecoveryKeySymbols * 5);
}

TEST(RecoveryKey, IsMadeFromTheFirstSourceThatGivesBytes) {
    EXPECT_EQ(make_recovery_key(KeySources{counting, ends}).value(), kCounted);
    EXPECT_EQ(make_recovery_key(KeySources{fails, ends}).value(),
              "G000000000000000000000000000000000000001");
    const auto none = make_recovery_key(KeySources{fails, nullptr});
    ASSERT_FALSE(none);
    EXPECT_STREQ(none.error().message.c_str(), vermilion::kNoRandomReason);
}

TEST(RecoveryKey, MadeFromTheSystemItIsShownAndReadBack) {
    const auto first = make_recovery_key(vermilion::system_key_sources());
    const auto second = make_recovery_key(vermilion::system_key_sources());
    ASSERT_TRUE(first && second);
    EXPECT_NE(first.value(), second.value());
    EXPECT_EQ(first.value().size(), vermilion::kRecoveryKeySymbols);
    EXPECT_EQ(read_recovery_key(vermilion::show_recovery_key(first.value())).value(),
              first.value());
    EXPECT_EQ(vermilion::show_recovery_key(kCounted), kCountedShown);
}

TEST(RecoveryKey, IsReadAsTyped) {
    const std::vector<std::string> read = {
        kCounted,
        kCountedShown,
        "000g4-0r40m-30e20-9185g-r38e1-w8124-gk2ga-hc5rr",
        " 000G4 0R40M\t30E2-0 9185GR38E1--W8124 GK2GA HC5RR\n",
        // O read as 0, I and L as 1.
        "oOOG4-OR4OM-3OE2O-9i85G-R38E1-W8l24-GK2GA-HC5RR",
        "000G4-0R40M-30E20-9I85G-R38E1-W8L24-GK2GA-HC5RR",
    };
    for (const std::string& typed : read) {
        const auto key = read_recovery_key(typed);
        ASSERT_TRUE(key) << typed;
        EXPECT_EQ(key.value(), kCounted) << typed;
    }
    const std::vector<std::string> refused = {
        "",
        "U00G4-0R40M-30E20-9185G-R38E1-W8124-GK2GA-HC5RR",
        kCounted.substr(1),
        kCounted + "0",
        "000G4-0R40M-30E20-9185G-R38E1-W8124-GK2GA-HC5R*",
        "000G4-0R40M-30E20-9185G-R38E1-W8124-GK2GA-HC5R\xc3\x84",
        "000G4\xe2\x80\x93"
        "0R40M-30E20-9185G-R38E1-W8124-GK2GA-HC5RR",
    };
    for (const std::string& typed : refused) {
        const auto key = read_recovery_key(typed);
        ASSERT_FALSE(key) << typed;
        EXPECT_STREQ(key.error().message.c_str(), vermilion::kNotRecoveryKeyMessage);
    }
}

TEST(Password, NeedsFifteenCharactersAndAtMost512BytesOfText) {
    const auto times = [](const std::string& text, std::size_t n) {
        std::string made;
        for (std::size_t i = 0; i < n; ++i) {
            made += text;
        }
        return made;
    };
    const std::vector<std::pair<std::string, bool>> cases = {
        {"", false},
        {times("a", 14), false},
        {times("a", 15), true},
        {times("\xc3\xa9", 14), false}, // 28 bytes, 14 characters
        {times("\xc3\xa9", 15), true},
        {times("a", 512), true},
        {times("a", 513), false},
        {times("\xe2\x82\xac", 170), true}, // 510 bytes
        {times("\xe2\x82\xac", 171), false},
        {times("a", 20) + std::string(1, '\0') + "b", false},
        {times("a", 20) + "\xff", false},
        {times("a", 20) + "\xed\xa0\x80", false}, // a UTF-16 surrogate
    };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        EXPECT_EQ(vermilion::is_password_allowed(cases[i].first), cases[i].second) << i;
    }
}

} // namespace
