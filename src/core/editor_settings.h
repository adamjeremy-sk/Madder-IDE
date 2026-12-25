// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The settings of the Settings window as one value, and how they are read from and written to
// settings.ini.

#pragma once

#include <cstdint>
#include <string>

#include "core/colour_mode.h"
#include "core/indent_style.h"
#include "core/settings_file.h"
#include "core/settings_keys.h"
#include "core/start_choice.h"

namespace vermilion {

struct EditorSettings {
    ColourMode colour_mode = ColourMode::System;
    // An id of core/languages.h, or empty: the system's language.
    std::string language = settings::kLanguageDefault;
    bool highlight_current_line = settings::kHighlightCurrentLineDefault;
    // A Pango font description; empty text means the system monospace font.
    std::string font = settings::kFontDefault;
    // 4 or 8.
    int tab_width = settings::kTabWidthDefault;
    IndentStyle indent_with = IndentStyle::Spaces;
    // A new line starts with the indentation of the line above.
    bool auto_indent = settings::kAutoIndentDefault;
    // With the cursor beside a bracket, it and its partner are shaded.
    bool highlight_matching_brackets = settings::kHighlightMatchingBracketsDefault;
    // The cursor's line stays in the middle of the view; a click centres its line as well.
    bool typewriter_mode = settings::kTypewriterModeDefault;
    bool typewriter_click = settings::kTypewriterClickDefault;
    // Spell checking for new documents, its language (empty: the system's) and the two word lists
    // it reads (LB-34).
    bool check_spelling = settings::kCheckSpellingDefault;
    std::string spelling_language = settings::kSpellingLanguageDefault;
    bool spelling_vermilion_words = settings::kSpellingVermilionWordsDefault;
    bool spelling_personal_words = settings::kSpellingPersonalWordsDefault;
    bool confirm_large_reload = settings::kConfirmLargeReloadDefault;
    // Characters on one line above which opening a file asks first.
    std::uint64_t long_line_limit = settings::kLongLineLimitDefault;
    // Megabytes (1,048,576 bytes each) above which opening a file asks first.
    std::uint64_t large_file_limit = settings::kLargeFileLimitDefault;
    // What the main window shows at a start.
    StartChoice start_choice = StartChoice::BlankPage;
    // The main window opens maximized.
    bool start_maximized = settings::kStartMaximizedDefault;
    // The size in pixels the main window opens at, each side kept between its bounds.
    int window_width = settings::kWindowWidthDefault;
    int window_height = settings::kWindowHeightDefault;
};

inline bool operator==(const EditorSettings& a, const EditorSettings& b) {
    return a.colour_mode == b.colour_mode && a.language == b.language &&
           a.highlight_current_line == b.highlight_current_line && a.font == b.font &&
           a.tab_width == b.tab_width && a.indent_with == b.indent_with &&
           a.auto_indent == b.auto_indent &&
           a.highlight_matching_brackets == b.highlight_matching_brackets &&
           a.typewriter_mode == b.typewriter_mode && a.typewriter_click == b.typewriter_click &&
           a.check_spelling == b.check_spelling && a.spelling_language == b.spelling_language &&
           a.spelling_vermilion_words == b.spelling_vermilion_words &&
           a.spelling_personal_words == b.spelling_personal_words &&
           a.confirm_large_reload == b.confirm_large_reload &&
           a.long_line_limit == b.long_line_limit && a.large_file_limit == b.large_file_limit &&
           a.start_choice == b.start_choice && a.start_maximized == b.start_maximized &&
           a.window_width == b.window_width && a.window_height == b.window_height;
}

inline bool operator!=(const EditorSettings& a, const EditorSettings& b) {
    return !(a == b);
}

// Every setting at its default.
EditorSettings default_settings();

// Brings every field into its allowed range: a tab width other than 4 or 8 becomes 4; the
// long-line limit is kept between settings::kLongLineLimitMin and settings::kLongLineLimitMax, the
// large-file limit between settings::kLargeFileLimitMin and settings::kLargeFileLimitMax, the
// window width between settings::kWindowWidthMin and settings::kWindowWidthMax and the window
// height between settings::kWindowHeightMin and settings::kWindowHeightMax; blanks (space, tab)
// around the font and the spelling language are cut. Nothing else changes. Applying it twice gives
// the same result as applying it once.
EditorSettings normalise_settings(EditorSettings settings);

// Reads every setting from `file` (already load()ed). A missing key, a value of the wrong type or
// a number too large for an int gives the key's default; a colour mode that is none of
// the words of colour_mode_id() gives System; a start choice that is not "blank_page" or
// "reopen_tabs" gives BlankPage; a tab width other than 4 or 8 gives 4; a long-line limit,
// large-file limit, window width or window height outside its bounds is moved to the nearest bound.
// The result is always normalised.
EditorSettings load_settings(const SettingsFile& file);

// Remembers in `file` (set_bool, set_int, set_string; the caller calls save()) the settings that
// differ from what load_settings(file) reads now, so settings.ini holds only keys the user changed
// and a setting changed back to its default is written out again. The values are normalised
// first. Nothing is remembered when nothing differs.
void store_settings(const EditorSettings& settings, SettingsFile& file);

} // namespace vermilion
