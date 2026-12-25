// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// EditorSettings: defaults, limits, and the reading and writing of settings.ini.

#include "core/editor_settings.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "core/languages.h"

namespace vermilion {

namespace {

std::string trim_blanks(const std::string& text) {
    const auto is_blank = [](char c) { return c == ' ' || c == '\t'; };
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && is_blank(text[begin])) {
        ++begin;
    }
    while (end > begin && is_blank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

} // namespace

EditorSettings default_settings() {
    return EditorSettings{};
}

EditorSettings normalise_settings(EditorSettings settings) {
    if (settings.tab_width != 4 && settings.tab_width != 8) {
        settings.tab_width = settings::kTabWidthDefault;
    }
    const std::uint64_t lowest = static_cast<std::uint64_t>(settings::kLongLineLimitMin);
    const std::uint64_t highest = static_cast<std::uint64_t>(settings::kLongLineLimitMax);
    settings.long_line_limit = std::min(std::max(settings.long_line_limit, lowest), highest);
    const std::uint64_t smallest = static_cast<std::uint64_t>(settings::kLargeFileLimitMin);
    const std::uint64_t largest = static_cast<std::uint64_t>(settings::kLargeFileLimitMax);
    settings.large_file_limit = std::min(std::max(settings.large_file_limit, smallest), largest);
    settings.window_width =
        std::clamp(settings.window_width, settings::kWindowWidthMin, settings::kWindowWidthMax);
    settings.window_height =
        std::clamp(settings.window_height, settings::kWindowHeightMin, settings::kWindowHeightMax);
    settings.language = known_language(settings.language);
    settings.font = trim_blanks(settings.font);
    settings.spelling_language = trim_blanks(settings.spelling_language);
    return settings;
}

EditorSettings load_settings(const SettingsFile& file) {
    EditorSettings result;
    result.colour_mode = parse_colour_mode(file.get_string(
        settings::kAppearanceGroup, settings::kColourMode, settings::kColourModeDefault));
    result.language = file.get_string(settings::kAppearanceGroup, settings::kLanguage,
                                      settings::kLanguageDefault);
    result.highlight_current_line =
        file.get_bool(settings::kAppearanceGroup, settings::kHighlightCurrentLine,
                      settings::kHighlightCurrentLineDefault);
    result.font = file.get_string(settings::kEditorGroup, settings::kFont, settings::kFontDefault);
    result.tab_width =
        file.get_int(settings::kEditorGroup, settings::kTabWidth, settings::kTabWidthDefault);
    result.indent_with = parse_indent_style(file.get_string(
        settings::kEditorGroup, settings::kIndentWith, settings::kIndentWithDefault));
    result.auto_indent =
        file.get_bool(settings::kEditorGroup, settings::kAutoIndent, settings::kAutoIndentDefault);
    result.highlight_matching_brackets =
        file.get_bool(settings::kEditorGroup, settings::kHighlightMatchingBrackets,
                      settings::kHighlightMatchingBracketsDefault);
    result.typewriter_mode = file.get_bool(settings::kEditorGroup, settings::kTypewriterMode,
                                           settings::kTypewriterModeDefault);
    result.typewriter_click = file.get_bool(settings::kEditorGroup, settings::kTypewriterClick,
                                            settings::kTypewriterClickDefault);
    result.check_spelling = file.get_bool(settings::kEditorGroup, settings::kCheckSpelling,
                                          settings::kCheckSpellingDefault);
    result.spelling_language = file.get_string(settings::kEditorGroup, settings::kSpellingLanguage,
                                               settings::kSpellingLanguageDefault);
    result.spelling_vermilion_words =
        file.get_bool(settings::kEditorGroup, settings::kSpellingVermilionWords,
                      settings::kSpellingVermilionWordsDefault);
    result.spelling_personal_words =
        file.get_bool(settings::kEditorGroup, settings::kSpellingPersonalWords,
                      settings::kSpellingPersonalWordsDefault);
    result.confirm_large_reload = file.get_bool(
        settings::kFilesGroup, settings::kConfirmLargeReload, settings::kConfirmLargeReloadDefault);
    const int limit = file.get_int(settings::kFilesGroup, settings::kLongLineLimit,
                                   settings::kLongLineLimitDefault);
    result.long_line_limit = limit < 0 ? 0u : static_cast<std::uint64_t>(limit);
    const int megabytes = file.get_int(settings::kFilesGroup, settings::kLargeFileLimit,
                                       settings::kLargeFileLimitDefault);
    result.large_file_limit = megabytes < 0 ? 0u : static_cast<std::uint64_t>(megabytes);
    result.start_choice = parse_start_choice(
        file.get_string(settings::kFilesGroup, settings::kOnStart, settings::kOnStartDefault));
    result.start_maximized = file.get_bool(settings::kWindowGroup, settings::kStartMaximized,
                                           settings::kStartMaximizedDefault);
    result.window_width =
        file.get_int(settings::kWindowGroup, settings::kWindowWidth, settings::kWindowWidthDefault);
    result.window_height = file.get_int(settings::kWindowGroup, settings::kWindowHeight,
                                        settings::kWindowHeightDefault);
    return normalise_settings(result);
}

void store_settings(const EditorSettings& settings, SettingsFile& file) {
    const EditorSettings next = normalise_settings(settings);
    const EditorSettings now = load_settings(file);
    if (next.colour_mode != now.colour_mode) {
        file.set_string(settings::kAppearanceGroup, settings::kColourMode,
                        colour_mode_id(next.colour_mode));
    }
    if (next.language != now.language) {
        file.set_string(settings::kAppearanceGroup, settings::kLanguage, next.language);
    }
    if (next.highlight_current_line != now.highlight_current_line) {
        file.set_bool(settings::kAppearanceGroup, settings::kHighlightCurrentLine,
                      next.highlight_current_line);
    }
    if (next.font != now.font) {
        file.set_string(settings::kEditorGroup, settings::kFont, next.font);
    }
    if (next.tab_width != now.tab_width) {
        file.set_int(settings::kEditorGroup, settings::kTabWidth, next.tab_width);
    }
    if (next.indent_with != now.indent_with) {
        file.set_string(settings::kEditorGroup, settings::kIndentWith,
                        indent_style_id(next.indent_with));
    }
    if (next.auto_indent != now.auto_indent) {
        file.set_bool(settings::kEditorGroup, settings::kAutoIndent, next.auto_indent);
    }
    if (next.highlight_matching_brackets != now.highlight_matching_brackets) {
        file.set_bool(settings::kEditorGroup, settings::kHighlightMatchingBrackets,
                      next.highlight_matching_brackets);
    }
    if (next.typewriter_mode != now.typewriter_mode) {
        file.set_bool(settings::kEditorGroup, settings::kTypewriterMode, next.typewriter_mode);
    }
    if (next.typewriter_click != now.typewriter_click) {
        file.set_bool(settings::kEditorGroup, settings::kTypewriterClick, next.typewriter_click);
    }
    if (next.check_spelling != now.check_spelling) {
        file.set_bool(settings::kEditorGroup, settings::kCheckSpelling, next.check_spelling);
    }
    if (next.spelling_language != now.spelling_language) {
        file.set_string(settings::kEditorGroup, settings::kSpellingLanguage,
                        next.spelling_language);
    }
    if (next.spelling_vermilion_words != now.spelling_vermilion_words) {
        file.set_bool(settings::kEditorGroup, settings::kSpellingVermilionWords,
                      next.spelling_vermilion_words);
    }
    if (next.spelling_personal_words != now.spelling_personal_words) {
        file.set_bool(settings::kEditorGroup, settings::kSpellingPersonalWords,
                      next.spelling_personal_words);
    }
    if (next.confirm_large_reload != now.confirm_large_reload) {
        file.set_bool(settings::kFilesGroup, settings::kConfirmLargeReload,
                      next.confirm_large_reload);
    }
    if (next.long_line_limit != now.long_line_limit) {
        file.set_int(settings::kFilesGroup, settings::kLongLineLimit,
                     static_cast<int>(next.long_line_limit));
    }
    if (next.large_file_limit != now.large_file_limit) {
        file.set_int(settings::kFilesGroup, settings::kLargeFileLimit,
                     static_cast<int>(next.large_file_limit));
    }
    if (next.start_choice != now.start_choice) {
        file.set_string(settings::kFilesGroup, settings::kOnStart,
                        start_choice_id(next.start_choice));
    }
    if (next.start_maximized != now.start_maximized) {
        file.set_bool(settings::kWindowGroup, settings::kStartMaximized, next.start_maximized);
    }
    if (next.window_width != now.window_width) {
        file.set_int(settings::kWindowGroup, settings::kWindowWidth, next.window_width);
    }
    if (next.window_height != now.window_height) {
        file.set_int(settings::kWindowGroup, settings::kWindowHeight, next.window_height);
    }
}

} // namespace vermilion
