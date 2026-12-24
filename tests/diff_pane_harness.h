// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The harness of the diff pane tests: a report of two texts, the main loop run until a fill is
// done, the text and the language of a pane and a window that shows it.

#pragma once

#include <glib.h>
#include <gtk/gtk.h>

#include <array>
#include <cstdio>
#include <memory>
#include <string>

#include "core/diff_fill.h"
#include "core/diff_job.h"
#include "diff_pixels.h"
#include "ui/diff_pane.h"

namespace diff_pane_harness {

// Rows of the report of kLeft against kRight: 0 a marker, 1 to 13 the same (the first 10 of them
// folded), 14 changed, 15 removed (a filler on the right), 16 the same, 17 added (a filler on the
// left, and the last row: empty there).
inline constexpr char kLeft[] = "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\nold\ndrop\nkeep\n";
inline constexpr char kRight[] = "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\nnew\nkeep\nextra\n";

// The report of `left` against `right`, both given as editor texts.
inline vermilion::DiffReport report_of(const std::string& left, const std::string& right) {
    const auto side = [](const std::string& text) {
        vermilion::SideSource source;
        source.kind = vermilion::SourceKind::Text;
        source.text = text;
        source.name = std::string(vermilion::kEditorName);
        source.place = std::string(vermilion::kEditorPlace);
        return source;
    };
    vermilion::DiffRequest request;
    request.left = side(left);
    request.right = side(right);
    return vermilion::compare_sides(vermilion::read_sides(request, {}), {});
}

// The buffer that the pane's view shows.
inline GtkTextBuffer* buffer_of(const vermilion::ui::DiffPane& pane) {
    return gtk_text_view_get_buffer(GTK_TEXT_VIEW(pane.view()));
}

// The id of the language of the buffer that the pane's view shows ("cpp"); empty for none.
inline std::string language_of(const vermilion::ui::DiffPane& pane) {
    GtkSourceLanguage* language = // borrowed: the language manager owns it
        gtk_source_buffer_get_language(GTK_SOURCE_BUFFER(buffer_of(pane)));
    return language != nullptr ? gtk_source_language_get_id(language) : "";
}

inline std::string text_of(GtkTextBuffer* buffer) {
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    std::unique_ptr<gchar, decltype(&g_free)> text(
        gtk_text_buffer_get_text(buffer, &start, &end, TRUE), &g_free);
    return text ? std::string(text.get()) : std::string();
}

// Runs the main loop until `flag` is set, for at most 10 seconds; the number of times it
// dispatched something.
inline int run_until(const bool& flag) {
    const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    int dispatched = 0;
    while (!flag && g_get_monotonic_time() < end) {
        if (g_main_context_iteration(nullptr, FALSE)) {
            ++dispatched;
        }
    }
    return dispatched;
}

// "#RRGGBBAA" of `colour`, each part rounded to a byte, so a failure shows the colour.
inline std::string hex(const GdkRGBA& colour) {
    const auto part = [](float value) { return static_cast<int>(value * 255.0F + 0.5F); };
    char text[16];
    std::snprintf(text, sizeof text, "#%02X%02X%02X%02X", part(colour.red), part(colour.green),
                  part(colour.blue), part(colour.alpha));
    return text;
}

// The colours of a paint, indexed by the shade, as one text.
inline std::string colours_of(const std::array<GdkRGBA, vermilion::kRowShadeCount>& colours) {
    std::string out;
    for (const GdkRGBA& colour : colours) {
        out += hex(colour) + " ";
    }
    return out;
}

// A window 400 by 300 pixels showing `child`, drawn before the constructor returns, for as long as
// it lives.
class Shown {
public:
    explicit Shown(GtkWidget* child) {
        window_ = gtk_window_new();
        gtk_window_set_default_size(GTK_WINDOW(window_), 400, 300);
        gtk_window_set_child(GTK_WINDOW(window_), child);
        gtk_window_present(GTK_WINDOW(window_));
        diff_pixels::wait_drawn(child);
    }
    ~Shown() { gtk_window_destroy(GTK_WINDOW(window_)); }
    Shown(const Shown&) = delete;
    Shown& operator=(const Shown&) = delete;

private:
    GtkWidget* window_ = nullptr;
};

} // namespace diff_pane_harness
