// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The program's stylesheet: one CSS provider on the display, with the sheets of one theme.

#pragma once

#include <gtk/gtk.h>

#include <memory>

#include "core/colour_mode.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// Owns the one GtkCssProvider that styles every window: a palette sheet, which defines the colour
// names, followed by the structure sheet of its look, which holds no colour of its own and uses
// those names. The classic look has classic_light.css or classic_dark.css and
// classic_structure.css; the standard look has standard_light.css or standard_dark.css and
// standard_structure.css. The provider is on the default display at APPLICATION priority, over the
// desktop's own theme; that theme's name is never changed. Switching the theme reloads the same
// provider, so windows that are open follow at once. Create it once, after GTK is initialised and
// the program's resources are registered, and keep it for the life of the program. Main loop only.
class Style {
    // Only install() can make this, so only install() can call the constructor below.
    struct Token {
        explicit Token() = default;
    };

public:
    // Builds the provider for `theme`, adds it to the default display and sets GTK's prefer-dark
    // flag to match it (see set_theme). Returns null, with the error
    // logged and nothing installed, when a stylesheet resource is missing or there is no display.
    static std::unique_ptr<Style> install(Theme theme);
    // For the callers that know only light and dark: the classic look.
    static std::unique_ptr<Style> install(bool dark) {
        return install(dark ? Theme::ClassicDark : Theme::ClassicLight);
    }

    // Takes the provider off the display; the windows go back to the desktop's own look.
    ~Style();

    Style(const Style&) = delete;
    Style& operator=(const Style&) = delete;

    // Switches the theme. Does nothing and returns true when `theme` is already in use. Otherwise
    // reloads the provider with its sheets and sets gtk-application-prefer-dark-theme to
    // is_dark(theme), but only when GTK's value differs: setting an unchanged value makes GTK
    // announce it again, and a listener that reacts to the announcement then loops. So a switch
    // between two light themes announces nothing. Returns false (logged) when a stylesheet
    // resource is missing; the look and the flag stay as they were.
    bool set_theme(Theme theme);
    // For the same callers.
    bool set_dark(bool dark) { return set_theme(dark ? Theme::ClassicDark : Theme::ClassicLight); }

    // The theme now in use, and whether its palette is dark.
    Theme theme() const { return theme_; }
    bool dark() const { return is_dark(theme_); }

    // The value of gtk-application-prefer-dark-theme as GTK had it before this program first set
    // it (read once, when the Style was installed). Follow-system detection needs it, because
    // once set_theme has run the flag shows our own choice, not the desktop's.
    bool prefer_dark_at_start() const { return prefer_dark_at_start_; }

    // Not for callers: it needs a Token, which only install() can make.
    Style(Token, gtkx::ObjectPtr<GtkCssProvider> provider, gtkx::SignalConnection parsing_errors,
          Theme theme, bool prefer_dark_at_start);

private:
    gtkx::ObjectPtr<GtkCssProvider> provider_; // full reference; the display holds its own
    gtkx::SignalConnection parsing_errors_;    // logs CSS errors; ends with the provider
    Theme theme_;
    bool prefer_dark_at_start_;
};

} // namespace vermilion::ui
