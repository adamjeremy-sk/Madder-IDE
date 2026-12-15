// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The seal of user.vpf: a code made from the file's whole text and the project's secret number.
// Only who has the number can make it, and the file never holds the number itself.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace vermilion {

// A seal is 64 hexadecimal digits in lower case, the value of the attribute "seal" on the root.
inline constexpr std::size_t kSealDigits = 64;

// The digits that stand in the place of the seal while it is made and checked.
inline constexpr const char* kNoSeal =
    "0000000000000000000000000000000000000000000000000000000000000000";

struct FileSeal {
    std::string digits; // the seal the text holds
    std::string digest; // the SHA-256 of the text with kNoSeal in its place, in hexadecimal digits
};

// The seal in `bytes`: the 64 digits after the first ` seal="`, with a `"` behind them. Nothing
// when that is not there. The rest of the text may be damaged, or no XML at all.
std::optional<FileSeal> find_seal(std::string_view bytes);

// Whether `seal` was made with the number `token` from the text it was found in: the HMAC-SHA-256
// of the digest with the number's digits as the key. False for a token that is not
// is_project_token(). The text is read once (find_seal), however many numbers are tried.
bool is_sealed_by(const FileSeal& seal, const std::string& token);

// `text` with the seal of `token` in the place find_seal() finds; unchanged when it finds none.
std::string seal_text(std::string text, const std::string& token);

} // namespace vermilion
