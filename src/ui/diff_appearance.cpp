// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// DiffAppearance: the settings and the desktop's answer, given to the style, font and launcher.

#include "ui/diff_appearance.h"

#include "ui/glib_timer.h"

namespace vermilion::ui {

DiffAppearance::DiffAppearance(Style* style, FontStyle* font_style, DiffLauncher& diff,
                               const EditorSettings& settings, bool ask_portal)
    : style_(style), font_style_(font_style), diff_(diff),
      controller_(*this, std::make_unique<GlibTimer>()) {
    // The hints come before start(), so System is right from the start.
    theme_ =
        SystemTheme::create(style != nullptr && style->prefer_dark_at_start(), ask_portal,
                            [this](const SystemHints& hints) { controller_.set_hints(hints); });
    if (theme_) {
        controller_.set_hints(theme_->hints());
    }
    controller_.start(settings);
}

DiffAppearance::~DiffAppearance() = default;

void DiffAppearance::apply_theme(Theme theme) {
    if (style_) {
        style_->set_theme(theme);
    }
}

void DiffAppearance::apply_look(const EditorLook& look) {
    if (font_style_) {
        font_style_->set_font(look.font);
    }
    diff_.apply_look(look);
}

void DiffAppearance::apply_long_line_limit(std::uint64_t limit) {
    diff_.set_long_line_limit(limit);
}

} // namespace vermilion::ui
