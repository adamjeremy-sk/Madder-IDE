// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff row colours: the style names, the built-in colours and the lookup in a scheme.

#include "ui/diff_colours.h"

#include <cstddef>
#include <string>

#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

// The colour of each RowShade as text, indexed by its value, in the light and the dark scheme
// file; None is never read.
constexpr std::array<const char*, kRowShadeCount> kLight = {"",        "#FFC8C8", "#C8F0C8",
                                                            "#FFEC9E", "#E2E2E2", "#CFCFCF"};
constexpr std::array<const char*, kRowShadeCount> kDark = {"",        "#662B2B", "#245A2E",
                                                           "#5A4F1A", "#2C2C2C", "#3C3C3C"};
// The band colour of each RowShade as text, indexed by its value; None and Marker are never read.
constexpr std::array<const char*, kRowShadeCount> kBandLight = {"",        "#FF9494", "#8CDC8C",
                                                                "#FFD84D", "#CACACA", ""};
constexpr std::array<const char*, kRowShadeCount> kBandDark = {"",        "#993939", "#318040",
                                                               "#85731F", "#3C3C3C", ""};
// The colour of the text of a marker row as text, in the light and the dark scheme file.
constexpr char kMarkerTextLight[] = "#505050";
constexpr char kMarkerTextDark[] = "#B4B4B4";

// The lookup that diff_shade_colour() does: the `attribute` of `name` in `scheme` or one of its
// parents when the style sets one and its text parses as a colour; `fallback` otherwise (a null
// scheme or name, no such style, a style that sets no `attribute`, an empty text, or one that is
// not a colour).
GdkRGBA colour_of(GtkSourceStyleScheme* scheme, const char* name, const char* attribute,
                  const GdkRGBA& fallback) {
    if (scheme == nullptr || name == nullptr) {
        return fallback;
    }
    GtkSourceStyle* style = gtk_source_style_scheme_get_style(scheme, name); // borrowed
    if (style == nullptr) {
        return fallback;
    }
    const std::string flag = std::string(attribute) + "-set";
    gboolean set = FALSE;
    gchar* raw = nullptr;
    g_object_get(style, flag.c_str(), &set, attribute, &raw, nullptr);
    const std::string text = gtkx::take_string(raw);
    GdkRGBA colour{};
    if (set == FALSE || text.empty() || !gdk_rgba_parse(&colour, text.c_str())) {
        return fallback;
    }
    return colour;
}

} // namespace

const char* diff_shade_style(RowShade shade) {
    switch (shade) {
    case RowShade::Removed:
        return "vermilion:diff-removed";
    case RowShade::Added:
        return "vermilion:diff-added";
    case RowShade::Changed:
        return "vermilion:diff-changed";
    case RowShade::Filler:
        return "vermilion:diff-filler";
    case RowShade::Marker:
        return "vermilion:diff-marker";
    case RowShade::None:
        break;
    }
    return nullptr;
}

GdkRGBA diff_shade_fallback(RowShade shade, bool dark) {
    GdkRGBA colour{};
    if (shade == RowShade::None) {
        return colour;
    }
    const std::size_t index = static_cast<std::size_t>(shade);
    gdk_rgba_parse(&colour, dark ? kDark[index] : kLight[index]);
    return colour;
}

GdkRGBA diff_shade_colour(GtkSourceStyleScheme* scheme, RowShade shade, bool dark) {
    return colour_of(scheme, diff_shade_style(shade), "line-background",
                     diff_shade_fallback(shade, dark));
}

std::array<GdkRGBA, kRowShadeCount> diff_shade_colours(GtkSourceStyleScheme* scheme, bool dark) {
    std::array<GdkRGBA, kRowShadeCount> colours{};
    for (std::size_t index = 0; index < kRowShadeCount; index++) {
        colours[index] = diff_shade_colour(scheme, static_cast<RowShade>(index), dark);
    }
    return colours;
}

GdkRGBA diff_marker_text_fallback(bool dark) {
    GdkRGBA colour{};
    gdk_rgba_parse(&colour, dark ? kMarkerTextDark : kMarkerTextLight);
    return colour;
}

GdkRGBA diff_marker_text_colour(GtkSourceStyleScheme* scheme, bool dark) {
    return colour_of(scheme, diff_shade_style(RowShade::Marker), "foreground",
                     diff_marker_text_fallback(dark));
}

const char* diff_band_style(RowShade shade) {
    switch (shade) {
    case RowShade::Removed:
        return "vermilion:diff-current-removed";
    case RowShade::Added:
        return "vermilion:diff-current-added";
    case RowShade::Changed:
        return "vermilion:diff-current-changed";
    case RowShade::Filler:
        return "vermilion:diff-current-filler";
    case RowShade::Marker:
        break;
    case RowShade::None:
        break;
    }
    return nullptr;
}

GdkRGBA diff_band_fallback(RowShade shade, bool dark) {
    if (diff_band_style(shade) == nullptr) {
        return GdkRGBA{};
    }
    const std::size_t index = static_cast<std::size_t>(shade);
    GdkRGBA colour{};
    gdk_rgba_parse(&colour, dark ? kBandDark[index] : kBandLight[index]);
    return colour;
}

std::array<GdkRGBA, kRowShadeCount> diff_band_colours(GtkSourceStyleScheme* scheme, bool dark) {
    std::array<GdkRGBA, kRowShadeCount> colours{};
    for (std::size_t index = 0; index < kRowShadeCount; index++) {
        const RowShade shade = static_cast<RowShade>(index);
        colours[index] = colour_of(scheme, diff_band_style(shade), "line-background",
                                   diff_band_fallback(shade, dark));
    }
    return colours;
}

GdkRGBA diff_word_colour(bool dark) {
    return dark ? GdkRGBA{0.0f, 0.0f, 0.0f, 0.40f} : GdkRGBA{0.90f, 0.55f, 0.0f, 0.35f};
}

} // namespace vermilion::ui
