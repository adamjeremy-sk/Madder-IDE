// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The indentation of a text: counted from the starts of its lines.

#include "core/indent_style.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace vermilion {

namespace {

constexpr const char* kSpacesId = "spaces";
constexpr const char* kTabsId = "tabs";
// GtkSourceView's ids of the two languages of makefiles.
constexpr const char* kMakefiles[] = {"makefile", "automake"};

// What one line begins with.
std::optional<IndentStyle> line_style(std::string_view line) {
    const std::size_t text = line.find_first_not_of(" \t\r");
    if (text == std::string_view::npos || text == 0) {
        return std::nullopt;
    }
    if (line[0] == '\t') {
        return IndentStyle::Tabs;
    }
    return line[1] == ' ' ? std::optional<IndentStyle>(IndentStyle::Spaces) : std::nullopt;
}

} // namespace

const char* indent_style_id(IndentStyle style) {
    return style == IndentStyle::Tabs ? kTabsId : kSpacesId;
}

IndentStyle parse_indent_style(const std::string& id) {
    return id == kTabsId ? IndentStyle::Tabs : IndentStyle::Spaces;
}

std::optional<IndentStyle> indent_style_of(std::string_view text) {
    text = text.substr(0, kIndentLookBytes);
    std::size_t tabs = 0;
    std::size_t spaces = 0;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        const std::optional<IndentStyle> style = line_style(text.substr(0, end));
        if (style) {
            ++(*style == IndentStyle::Tabs ? tabs : spaces);
        }
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    if (tabs == spaces) {
        return std::nullopt;
    }
    return tabs > spaces ? IndentStyle::Tabs : IndentStyle::Spaces;
}

IndentStyle indent_style_for(const std::string& language, std::optional<IndentStyle> found,
                             IndentStyle chosen) {
    if (language == kMakefiles[0] || language == kMakefiles[1]) {
        return IndentStyle::Tabs;
    }
    return found.value_or(chosen);
}

} // namespace vermilion
