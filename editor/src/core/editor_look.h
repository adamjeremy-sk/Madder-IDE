// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the editor pages take from the settings apart from the stylesheet: scheme, current line,
// tab, font, auto-indent and bracket shading.

#pragma once

#include <string>

#include "core/editor_settings.h"

namespace vermilion {

// The part of the settings that every editor page takes. The colour mode is not in it: it has
// been turned into `dark` (see resolve_dark in core/colour_mode.h).
struct EditorLook {
    // Which editor scheme: the dark one or the light one.
    bool dark = false;
    // The band under the line with the cursor.
    bool highlight_current_line = settings::kHighlightCurrentLineDefault;
    // 4 or 8: how wide a tab is drawn, and how many spaces the Tab key inserts.
    int tab_width = settings::kTabWidthDefault;
    // What the Tab key types in a document that is not indented yet (core/indent_style.h).
    IndentStyle indent_with = IndentStyle::Spaces;
    // A Pango font description; empty text means the system monospace font.
    std::string font = settings::kFontDefault;
    // Enter starts the new line with the indentation of the line above.
    bool auto_indent = settings::kAutoIndentDefault;
    // The bracket beside the cursor and its partner are shaded.
    bool highlight_matching_brackets = settings::kHighlightMatchingBracketsDefault;
    // Typewriter mode, and whether a click centres its line as well.
    bool typewriter_mode = settings::kTypewriterModeDefault;
    bool typewriter_click = settings::kTypewriterClickDefault;
};

inline bool operator==(const EditorLook& a, const EditorLook& b) {
    return a.dark == b.dark && a.highlight_current_line == b.highlight_current_line &&
           a.tab_width == b.tab_width && a.indent_with == b.indent_with && a.font == b.font &&
           a.auto_indent == b.auto_indent &&
           a.highlight_matching_brackets == b.highlight_matching_brackets &&
           a.typewriter_mode == b.typewriter_mode && a.typewriter_click == b.typewriter_click;
}

inline bool operator!=(const EditorLook& a, const EditorLook& b) {
    return !(a == b);
}

// The look for `values` and the decision `dark`. The values are normalised first
// (normalise_settings in core/editor_settings.h), so the tab width is 4 or 8 and the font has no
// blanks around it.
inline EditorLook make_look(const EditorSettings& values, bool dark) {
    const EditorSettings clean = normalise_settings(values);
    EditorLook look;
    look.dark = dark;
    look.highlight_current_line = clean.highlight_current_line;
    look.tab_width = clean.tab_width;
    look.indent_with = clean.indent_with;
    look.font = clean.font;
    look.auto_indent = clean.auto_indent;
    look.highlight_matching_brackets = clean.highlight_matching_brackets;
    look.typewriter_mode = clean.typewriter_mode;
    look.typewriter_click = clean.typewriter_click;
    return look;
}

} // namespace vermilion
