// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The look of the program while the diff window is its only window (`vermilion --diff`).

#pragma once

#include <cstdint>
#include <memory>

#include "core/editor_look.h"
#include "core/editor_settings.h"
#include "ui/appearance_controller.h"
#include "ui/diff_launcher.h"
#include "ui/font_style.h"
#include "ui/style.h"
#include "ui/system_theme.h"

namespace vermilion::ui {

// Gives the program its look while there is no main window (M2.6, amendment A15), as the main
// window does while it exists: the settings it is given, and the desktop's light or dark answer
// followed through a SystemTheme, decided by an AppearanceController with a GlibTimer (100 ms
// after the last change). It is that controller's Host: the theme goes to the style, the font
// of the look to the font style, the look and the long-line limit to the launcher. A main window
// gives the same parts their look itself, so this object is destroyed before a main window is
// made. Main loop only.
class DiffAppearance final : public AppearanceController::Host {
public:
    // `style` and `font_style` (either may be null: that part is left alone) and `diff` are
    // borrowed and must outlive this object. Takes the desktop's hints of now when there is a
    // display (SystemTheme::create, with the style's prefer_dark_at_start(), false without a
    // style), then applies `settings` at once (AppearanceController::start), so the palette, the
    // look and the limit are all given before the constructor returns. `ask_portal` false never
    // talks to D-Bus (tests).
    DiffAppearance(Style* style, FontStyle* font_style, DiffLauncher& diff,
                   const EditorSettings& settings, bool ask_portal);
    // Nothing is applied after this: the desktop is no longer followed and a change that waits is
    // dropped.
    ~DiffAppearance() override;

    DiffAppearance(const DiffAppearance&) = delete;
    DiffAppearance& operator=(const DiffAppearance&) = delete;

    // Style::set_theme(theme) when there is a style.
    void apply_theme(Theme theme) override;

    // FontStyle::set_font(look.font) when there is a font style, then DiffLauncher::apply_look.
    void apply_look(const EditorLook& look) override;

    // DiffLauncher::set_long_line_limit(limit).
    void apply_long_line_limit(std::uint64_t limit) override;

private:
    Style* style_;          // borrowed, may be null
    FontStyle* font_style_; // borrowed, may be null
    DiffLauncher& diff_;    // borrowed
    AppearanceController controller_;
    // Declared last, so it goes first: no hint reaches the controller while the rest goes.
    std::unique_ptr<SystemTheme> theme_;
};

} // namespace vermilion::ui
