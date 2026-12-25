// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// AppearanceHost: the theme, the look of the pages, the font and the two limits on opening.

#include "ui/appearance_host.h"

#include <utility>

namespace vermilion::ui {

AppearanceHost::AppearanceHost(Style* style, FontStyle* font_style, DocumentTabs& tabs,
                               std::function<void(std::uint64_t)> long_line_limit,
                               std::function<void(const EditorLook&)> look,
                               std::function<void(std::uint64_t)> large_file_limit,
                               std::function<void()> themed)
    : style_(style), font_style_(font_style), tabs_(tabs),
      long_line_limit_(std::move(long_line_limit)), look_(std::move(look)),
      large_file_limit_(std::move(large_file_limit)), themed_(std::move(themed)) {}

void AppearanceHost::apply_theme(Theme theme) {
    if (style_ != nullptr) {
        style_->set_theme(theme);
    }
    if (themed_) {
        themed_();
    }
}

void AppearanceHost::apply_look(const EditorLook& look) {
    tabs_.set_look(look);
    if (font_style_ != nullptr) {
        font_style_->set_font(look.font);
    }
    if (look_) {
        look_(look);
    }
}

void AppearanceHost::apply_long_line_limit(std::uint64_t limit) {
    if (long_line_limit_) {
        long_line_limit_(limit);
    }
}

void AppearanceHost::apply_large_file_limit(std::uint64_t limit_mb) {
    if (large_file_limit_) {
        large_file_limit_(limit_mb);
    }
}

} // namespace vermilion::ui
