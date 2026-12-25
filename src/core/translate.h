// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The program's texts in the person's language, through gettext.

#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>

namespace vermilion {

// Every text that a person reads goes through one of the four functions below, with the English
// text as a literal in the call: tools/update_translations.sh collects those literals into
// po/vermilion.pot, and the files beside it hold the translations. A text is a whole sentence, or a
// whole clause where another one follows it, never a piece of one: other languages put the words in
// another order. What changes in it has a name in braces, "Opened “{title}”.", which fill() fills
// in. A comment that begins with "Translators:", right above the call, is shown to them.
//
// Until start_translations() is called, as in the tests, each gives the English text.

// `text` in the person's language, or as it is when nobody has translated it.
const char* tr(const char* text);

// The text for `count` things: `one` is the English for 1, `many` for every other number. A
// language has as many forms as it needs (Russian three, Indonesian one).
const char* tr_count(const char* one, const char* many, std::uint64_t count);

// `text` where the same English word means two things; `where` tells them apart and is never shown.
const char* tr_in(const char* where, const char* text);

// Marks a literal that is kept first and given to tr() where it is shown, as in a constant.
constexpr const char* tr_later(const char* text) {
    return text;
}

// Whether the texts are translated: false in English, and before start_translations().
bool translated();

// One name of a text and what stands in its place.
struct Filling {
    const char* name;
    std::string value;
};

// `text` with every {name} replaced by its value; a name that is not among `fillings` stays. What
// is filled in is not looked at again, so a title may hold braces.
std::string fill(const std::string& text, std::initializer_list<Filling> fillings);

// Switches the four functions on. `folder` holds LANGUAGE/LC_MESSAGES/vermilion.mo (the
// running program's, core/editor_program.h); `language` is
// the choice of Settings ("de", "pt_BR", "en"), or empty for the system's. The choice holds for the
// texts of GTK too. Call it once, before the first text and before GTK starts.
void start_translations(const std::string& folder, const std::string& language);

} // namespace vermilion
