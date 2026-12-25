// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The languages of the program's own texts.

#pragma once

#include <array>
#include <string>

namespace vermilion {

// A language as settings.ini and gettext write it ("de", "pt_BR") and as its speakers do.
struct Language {
    const char* id;
    const char* name;
};

// English, in which the texts are written, first; then those of po/LINGUAS by their names.
inline constexpr std::array<Language, 7> kLanguages = {{{"en", "English"},
                                                        {"id", "Bahasa Indonesia"},
                                                        {"de", "Deutsch"},
                                                        {"es", "Español"},
                                                        {"fr", "Français"},
                                                        {"pt_BR", "Português (Brasil)"},
                                                        {"ru", "Русский"}}};

// The id that `text` is, or an empty text, the system's language, for anything else.
inline std::string known_language(const std::string& text) {
    for (const Language& language : kLanguages) {
        if (text == language.id) {
            return text;
        }
    }
    return std::string();
}

} // namespace vermilion
