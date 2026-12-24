// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The names of the settings in settings.ini: groups, keys and defaults (a name never changes).

#pragma once

namespace vermilion::settings {

// [appearance]
inline constexpr const char* kAppearanceGroup = "appearance";

// Light, dark or follow the system: the text "light", "dark" or "system".
inline constexpr const char* kColourMode = "colour_mode";
inline constexpr const char* kColourModeDefault = "system";

// The band under the line with the cursor. Boolean.
inline constexpr const char* kHighlightCurrentLine = "highlight_current_line";
inline constexpr bool kHighlightCurrentLineDefault = true;

// The language of the program's texts: an id of core/languages.h ("de", "pt_BR"), or empty text for
// the system's, and that is the default. It holds from the next start on. Text.
inline constexpr const char* kLanguage = "language";
inline constexpr const char* kLanguageDefault = "";

// [editor]
inline constexpr const char* kEditorGroup = "editor";

// The editor font as a Pango font description, for example "DejaVu Sans Mono 11". Empty text means
// the system monospace font, and that is the default.
inline constexpr const char* kFont = "font";
inline constexpr const char* kFontDefault = "";
// The font the settings page shows (greyed out) while the system monospace font is in use, and
// switches to first when that box is unchecked: the generic family Monospace, which the system maps
// to its own monospace font.
inline constexpr const char* kFontFirstChoice = "Monospace 12";

// How wide a tab is, and how many spaces the Tab key inserts: 4 or 8. Integer.
inline constexpr const char* kTabWidth = "tab_width";
inline constexpr int kTabWidthDefault = 4;

// What the Tab key types in a document that is not indented yet: "spaces" or "tabs"
// (core/indent_style.h). Text.
inline constexpr const char* kIndentWith = "indent_with";
inline constexpr const char* kIndentWithDefault = "spaces";

// A new line starts with the indentation of the line above (GtkSourceView's auto-indent). Boolean.
inline constexpr const char* kAutoIndent = "auto_indent";
inline constexpr bool kAutoIndentDefault = true;

// With the cursor beside a bracket, it and its partner are shaded. Boolean.
inline constexpr const char* kHighlightMatchingBrackets = "highlight_matching_brackets";
inline constexpr bool kHighlightMatchingBracketsDefault = false;

// Typewriter mode: the cursor's line stays in the middle of the view while the text moves
// (ui/typewriter_scroll.h); and whether a click with the mouse centres its line as well. Booleans.
inline constexpr const char* kTypewriterMode = "typewriter_mode";
inline constexpr bool kTypewriterModeDefault = false;
inline constexpr const char* kTypewriterClick = "typewriter_click";
inline constexpr bool kTypewriterClickDefault = false;

// Spell checking (LB-34): misspelt words in the comments and strings of code, and in all of a
// text, get a dotted red line; the default for every document, which Tools > Check Spelling turns
// on or off for the document at hand. Boolean.
inline constexpr const char* kCheckSpelling = "check_spelling";
inline constexpr bool kCheckSpellingDefault = false;

// The language spelling is checked in: the tag of an installed dictionary, such as "en_GB". Empty
// text means the system's language, and that is the default. Text.
inline constexpr const char* kSpellingLanguage = "spelling_language";
inline constexpr const char* kSpellingLanguageDefault = "";

// The words of Vermilion's own list (words.txt in the settings folder; in the IDE inside a project,
// the project's .vermilion/dictionary.txt) count as spelt right, and the right-click menu offers to
// add a word to it. Boolean.
inline constexpr const char* kSpellingVermilionWords = "spelling_vermilion_words";
inline constexpr bool kSpellingVermilionWordsDefault = true;

// The words of the personal list that Enchant keeps for every program (~/.config/enchant) count as
// spelt right, and the right-click menu offers to add a word to it. Boolean.
inline constexpr const char* kSpellingPersonalWords = "spelling_personal_words";
inline constexpr bool kSpellingPersonalWordsDefault = true;

// [files]
inline constexpr const char* kFilesGroup = "files";

// Ask before File > Reload from Disk replaces a clean tab over 10 MB. Boolean.
inline constexpr const char* kConfirmLargeReload = "confirm_large_reload";
inline constexpr bool kConfirmLargeReloadDefault = true;

// Above this many characters on one line, opening a file asks first. Integer, kept between the
// two bounds.
inline constexpr const char* kLongLineLimit = "long_line_limit";
inline constexpr int kLongLineLimitDefault = 350000;
inline constexpr int kLongLineLimitMin = 10000;
inline constexpr int kLongLineLimitMax = 5000000;

// Above this many megabytes (1,048,576 bytes each, as everywhere in the program), opening a file
// asks first. Integer, kept between the two bounds.
inline constexpr const char* kLargeFileLimit = "large_file_limit";
inline constexpr int kLargeFileLimitDefault = 100;
inline constexpr int kLargeFileLimitMin = 10;
inline constexpr int kLargeFileLimitMax = 10000;

// What the main window shows at a start: "blank_page" or "reopen_tabs" (start_choice.h).
inline constexpr const char* kOnStart = "on_start";
inline constexpr const char* kOnStartDefault = "blank_page";

// [window]
inline constexpr const char* kWindowGroup = "window";

// Open the main window maximized. Boolean.
inline constexpr const char* kStartMaximized = "start_maximized";
inline constexpr bool kStartMaximizedDefault = false;

// The size in pixels the main window opens at, and returns to when it is un-maximized. Integers,
// each kept between its two bounds.
inline constexpr const char* kWindowWidth = "width";
inline constexpr int kWindowWidthDefault = 1100;
inline constexpr int kWindowWidthMin = 640;
inline constexpr int kWindowWidthMax = 7680;
inline constexpr const char* kWindowHeight = "height";
inline constexpr int kWindowHeightDefault = 700;
inline constexpr int kWindowHeightMin = 400;
inline constexpr int kWindowHeightMax = 4320;

} // namespace vermilion::settings
