// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The colours of the diff rows and of the marker text: from a style scheme, or built-in copies.

#pragma once

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <array>

#include "core/diff_fill.h"

namespace vermilion::ui {

// The style of the scheme files (src/ui/resources/styles) whose line background is the colour of
// `shade`: "vermilion:diff-removed", "vermilion:diff-added", "vermilion:diff-changed",
// "vermilion:diff-filler" or "vermilion:diff-marker"; nullptr for None.
const char* diff_shade_style(RowShade shade);

// The built-in colour of `shade`: the line background of its style in the light scheme file
// (`dark` false) or in the dark one, for a scheme that lacks the style (amendment A11; a test
// pins the two equal). None gives a clear colour: all four parts 0.
GdkRGBA diff_shade_fallback(RowShade shade, bool dark);

// The colour of `shade` in `scheme` (borrowed; may be null): the line background of the style
// diff_shade_style(shade) when the scheme or one of its parents has that style, the style sets a
// line background and its text parses as a colour; otherwise diff_shade_fallback(shade, dark).
// None gives diff_shade_fallback(None, dark) without asking the scheme.
GdkRGBA diff_shade_colour(GtkSourceStyleScheme* scheme, RowShade shade, bool dark);

// diff_shade_colour() of every RowShade, indexed by its value: the colours of a DiffPaint.
std::array<GdkRGBA, kRowShadeCount> diff_shade_colours(GtkSourceStyleScheme* scheme, bool dark);

// The built-in colour of the text of a marker row: the foreground of the style
// diff_shade_style(RowShade::Marker) in the light scheme file (`dark` false) or in the dark one
// (amendment A13; a test pins the two equal).
GdkRGBA diff_marker_text_fallback(bool dark);

// The colour of the text of a marker row in `scheme` (borrowed; may be null): the foreground of
// the style diff_shade_style(RowShade::Marker) when the scheme or one of its parents has that
// style, the style sets a foreground and its text parses as a colour; otherwise
// diff_marker_text_fallback(dark).
GdkRGBA diff_marker_text_colour(GtkSourceStyleScheme* scheme, bool dark);

// The style of the scheme files whose line background is the colour of `shade` in the band of the
// current change: "vermilion:diff-current-removed", "vermilion:diff-current-added",
// "vermilion:diff-current-changed" or "vermilion:diff-current-filler"; nullptr for None and
// Marker (a marker row is never part of a change).
const char* diff_band_style(RowShade shade);

// The built-in band colour of `shade`: the line background of its style in the light scheme file
// (`dark` false) or in the dark one. None and Marker give a clear colour: all four parts 0.
GdkRGBA diff_band_fallback(RowShade shade, bool dark);

// The band colour of every RowShade in `scheme` (borrowed; may be null), indexed by its value: the
// `band` of a DiffPaint. Each is looked up as diff_shade_colour() looks up a row colour, with
// diff_band_style() and diff_band_fallback() in place of diff_shade_style() and
// diff_shade_fallback(); None and Marker give the clear colour without asking the scheme.
std::array<GdkRGBA, kRowShadeCount> diff_band_colours(GtkSourceStyleScheme* scheme, bool dark);

// What is laid over the words that differ in a Changed row: see-through, so that it shows on the
// row's own colour and on the band's alike.
GdkRGBA diff_word_colour(bool dark);

} // namespace vermilion::ui
