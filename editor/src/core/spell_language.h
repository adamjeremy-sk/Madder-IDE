// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The language spelling is checked in: what a language tag may be, and which one to use.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vermilion {

// The most characters of a language tag.
inline constexpr std::size_t kLanguageTagLength = 32;

// Whether `tag` can name a dictionary: 2 to kLanguageTagLength ASCII letters, digits and
// underscores, starting with a letter ("en", "en_GB", "de_DE_frami"; Enchant refuses any other
// character).
bool is_language_tag(std::string_view tag);

// The language of a locale name as a dictionary is tagged: "en_GB.UTF-8@euro" gives "en_GB", "en"
// gives "en", and "C", "POSIX" or anything that is not then a language tag gives "".
std::string locale_language(std::string_view locale);

// The dictionary to check in, of the `installed` ones (Enchant's tags, sorted): `wanted` (a
// document's own language or the one of Settings) when it is installed; otherwise the first of
// `locales` (the system's language names, most wanted first, as g_get_language_names() gives them)
// whose locale_language() is installed; otherwise the first installed dictionary of the language
// of the first locale that has one ("en_US" for en_CA); otherwise the first installed; "" when
// none is installed.
std::string choose_spell_language(std::string_view wanted, const std::vector<std::string>& locales,
                                  const std::vector<std::string>& installed);

// The dictionary a document checks in: `own` (its own choice, from the right-click menu) when it is
// installed, else choose_spell_language() of `chosen` (the language of Settings).
std::string choose_document_language(std::string_view own, std::string_view chosen,
                                     const std::vector<std::string>& locales,
                                     const std::vector<std::string>& installed);

} // namespace vermilion
