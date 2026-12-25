// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The theme that the person chose (or follow the system) and the theme that it comes to.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vermilion {

// The user's choice, Theme in the Settings window. Light and Dark are the classic look, shown there
// as Classic Light and Classic Dark: they keep the names and the stored words they had while it was
// the only look. StandardLight and StandardDark are the rounded, flat look, shown as Light and
// Dark. System, the default, is that look and ClassicSystem the classic one, light or dark as the
// desktop says.
enum class ColourMode { Light, Dark, System, StandardLight, StandardDark, ClassicSystem };

// What a choice comes to: one of the program's stylesheets with one of its palettes.
enum class Theme { ClassicLight, ClassicDark, StandardLight, StandardDark };

// Whether the theme's palette is dark.
bool is_dark(Theme theme);

// The text kept in settings.ini: "light", "dark", "system", "standard_light", "standard_dark" or
// "classic_system".
const char* colour_mode_id(ColourMode mode);

// The inverse of colour_mode_id. Blanks (space, tab) around the text are ignored and the case of
// ASCII letters does not matter. Anything else, the empty text included, gives System.
ColourMode parse_colour_mode(std::string_view text);

// What the desktop's settings portal means by its "color-scheme" value: 1 is "prefer dark" (true),
// 2 is "prefer light" (false), 0 is "no preference" and any other value is unknown (nothing).
std::optional<bool> portal_dark_from_color_scheme(std::uint32_t value);

// What the desktop says, gathered by the interface layer.
struct SystemHints {
    // The answer of the desktop's settings portal: true for dark, false for light, nothing when
    // there is no answer (no portal, or the portal has no preference).
    std::optional<bool> portal_dark;
    // The name of the GTK theme in use, for example "Greybird-dark".
    std::string theme_name;
    // Whether GTK was set to prefer a dark theme before this program set anything.
    bool prefer_dark_at_start = false;
};

// The theme of a choice. System gives StandardDark or StandardLight by resolve_dark(), and
// ClassicSystem ClassicDark or ClassicLight. The others have their own, whatever the hints say.
Theme resolve_theme(ColourMode mode, const SystemHints& hints);

// Whether the interface is dark. The light choices give false and the dark ones give true, whatever
// the hints say. The two system choices take the first answer found: the portal's answer when there
// is one; otherwise true when the theme name ends in "-dark" (the case of ASCII letters does not
// matter, and the name must be longer than "-dark"); otherwise the flag as it was at the start.
bool resolve_dark(ColourMode mode, const SystemHints& hints);

} // namespace vermilion
