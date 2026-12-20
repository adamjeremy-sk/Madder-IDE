// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The language spelling is checked in: what a language tag may be, and which one to use.

#pragma once

#include <cstddef>
#include <string_view>

namespace vermilion {

// The most characters of a language tag.
inline constexpr std::size_t kLanguageTagLength = 32;

// Whether `tag` can name a dictionary: 2 to kLanguageTagLength ASCII letters, digits and
// underscores, starting with a letter ("en", "en_GB", "de_DE_frami"; Enchant refuses any other
// character).
bool is_language_tag(std::string_view tag);

} // namespace vermilion
