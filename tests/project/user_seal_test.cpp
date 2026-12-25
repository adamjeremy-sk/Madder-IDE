// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the seal of user.xml: a known one, a text changed anywhere, another number, and where
// the seal is looked for.

#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "project/user_seal.h"

namespace {

using madder::FileSeal;

const std::string kMine = "9f2c61d0a7b84e53c1f09d2e7a6b3c48";
const std::string kZeros = madder::kNoSeal;

// Whether `text` holds a seal made with `token`.
bool sealed(const std::string& text, const std::string& token = kMine) {
    const std::optional<FileSeal> seal = madder::find_seal(text);
    return seal.has_value() && madder::is_sealed_by(*seal, token);
}

// Worked out with another program (Python's hashlib and hmac).
TEST(UserSealTest, AKnownSeal) {
    EXPECT_EQ(madder::seal_text("<user seal=\"" + kZeros + "\"/>", kMine),
              "<user seal=\"69ca21c6a3ad62774a513a330a4d1596603d3c0658df2841e0f6ec47468d048e\"/>");
    EXPECT_EQ(kZeros, std::string(madder::kSealDigits, '0'));
}

TEST(UserSealTest, AChangeAnywhereBreaksIt) {
    const std::string text = madder::seal_text(
        "<user format=\"1\" seal=\"" + kZeros + "\"><tab>a</tab>\n</user>\n", kMine);
    ASSERT_TRUE(sealed(text));
    for (std::size_t i = 0; i < text.size(); ++i) {
        std::string changed = text;
        changed[i] = changed[i] == '0' ? '1' : '0';
        EXPECT_FALSE(sealed(changed)) << i;
        EXPECT_FALSE(sealed(text.substr(0, i))) << i;
    }
    EXPECT_FALSE(sealed(text + " "));
    EXPECT_FALSE(sealed(" " + text));
}

// Without a number anyone could make the seal, so a text sealed with none is nobody's.
TEST(UserSealTest, OnlyTheNumberItWasMadeWithFits) {
    const std::string blank = "<user seal=\"" + kZeros + "\"/>";
    const std::string text = madder::seal_text(blank, kMine);
    EXPECT_FALSE(sealed(text, std::string(32, 'b')));
    EXPECT_FALSE(sealed(blank));
    for (const std::string& none : {std::string(), std::string("t"), kMine + "0"}) {
        EXPECT_FALSE(sealed(madder::seal_text(blank, none), none)) << none;
    }
}

TEST(UserSealTest, WhereTheSealIs) {
    for (const std::string& none :
         {std::string(), std::string("<user/>"), std::string("<user seal=\""),
          "<user seal=\"" + kZeros, "<user seal=\"" + kZeros + "0\"/>",
          "<user seal=\"" + kZeros.substr(1) + "\"/>",
          "<user seal=\"" + std::string(64, 'A') + "\"/>", "<user unseal=\"" + kZeros + "\"/>",
          "<!-- seal=\"\" --><user seal=\"" + kZeros + "\"/>"}) {
        EXPECT_FALSE(madder::find_seal(none).has_value()) << none;
        EXPECT_EQ(madder::seal_text(none, kMine), none);
    }
    const std::string ones(64, '1');
    const auto first = madder::find_seal("\xff seal=\"" + ones + "\" seal=\"" + kZeros + "\"");
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->digits, ones);
}

} // namespace
