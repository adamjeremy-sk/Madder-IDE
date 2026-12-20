// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Language tags for spell checking: the check of a tag.

#include "core/spell_language.h"

#include <glib.h>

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

} // namespace vermilion
