// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Language tags for spell checking: the check of a tag, a locale's language and the choice of a
// dictionary.

#include "core/spell_language.h"

#include <glib.h>

#include <algorithm>

namespace vermilion {

bool is_language_tag(std::string_view tag) {
    if (tag.size() < 2 || tag.size() > kLanguageTagLength || !g_ascii_isalpha(tag.front())) {
        return false;
    }
    for (const char c : tag) {
        if (!g_ascii_isalnum(c) && c != '_') {
            return false;
        }
    }
    return true;
}

std::string locale_language(std::string_view locale) {
    const std::size_t end = std::min(locale.find_first_of(".@"), locale.size());
    const std::string_view language = locale.substr(0, end);
    if (language == "POSIX" || !is_language_tag(language)) { // "C" is too short for a tag
        return std::string();
    }
    return std::string(language);
}

std::string choose_spell_language(std::string_view wanted, const std::vector<std::string>& locales,
                                  const std::vector<std::string>& installed) {
    const auto has = [&installed](std::string_view tag) {
        return std::find(installed.begin(), installed.end(), tag) != installed.end();
    };
    if (!wanted.empty() && has(wanted)) {
        return std::string(wanted);
    }
    for (const std::string& locale : locales) {
        const std::string language = locale_language(locale);
        if (!language.empty() && has(language)) {
            return language;
        }
    }
    for (const std::string& locale : locales) {
        const std::string language = locale_language(locale);
        const std::string prefix = language.substr(0, language.find('_'));
        for (const std::string& tag : installed) {
            if (!prefix.empty() && (tag == prefix || tag.rfind(prefix + "_", 0) == 0)) {
                return tag;
            }
        }
    }
    return installed.empty() ? std::string() : installed.front();
}

std::string choose_document_language(std::string_view own, std::string_view chosen,
                                     const std::vector<std::string>& locales,
                                     const std::vector<std::string>& installed) {
    if (std::find(installed.begin(), installed.end(), own) != installed.end()) {
        return std::string(own);
    }
    return choose_spell_language(chosen, locales, installed);
}

} // namespace vermilion
