// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Appearance tab of the Settings window: theme, current line, editor font, and the size
// of the main window at a start.

#pragma once

#include <gtk/gtk.h>

#include <optional>
#include <string>
#include <vector>

#include "core/colour_mode.h"
#include "core/editor_settings.h"
#include "core/window_size.h"
#include "ui/gtkx/signal.h"
#include "ui/settings_page.h"

namespace vermilion::ui {

// The fields colour_mode, highlight_current_line and font of EditorSettings (design of M2.5), and
// start_maximized, window_width and window_height, which act at the next start (design of M2.7), in
// two columns (M2.8). The row "Theme:" with a drop-down of System, Light, Classic Light, Dark and
// Classic Dark (LB-44), and the row "Language:" with System and the languages of core/languages.h
// (language, which acts at the next start), and beside it, when the texts are translated, a link to
// the page where a wrong one is reported; then the check boxes: "Highlight current line" alone on
// its row; "Use system font" (the system's monospace font) with the font button beside it, which is
// disabled while the box is checked (the font dialog lists monospace fonts only); "Start maximized"
// with, beside it, a number box for the width, "x", one for the height (each running between its
// bounds in settings_keys.h), "pixels" and a button "Use current size", which puts the size of the
// last show_window_size() into the two boxes and is disabled while that size is nothing.
class AppearancePage : public SettingsPage {
public:
    AppearancePage();

    GtkWidget* widget() const override { return grid_; }
    void store(EditorSettings& settings) const override;
    void show_window_size(const std::optional<WindowSize>& size) override;

    // Where each choice stands in the drop-down: System 0, Classic System 1, Light (StandardLight)
    // 2, Classic Light (Light) 3, Dark (StandardDark) 4, Classic Dark (Dark) 5.
    static unsigned colour_mode_index(ColourMode mode);
    // The inverse; an index outside 0 to 5 gives System.
    static ColourMode colour_mode_at(unsigned index);

    // Where a language of core/languages.h stands in its drop-down: System, for an empty or an
    // unknown id, 0, then the languages in their order; and the inverse.
    static unsigned language_index(const std::string& id);
    static std::string language_at(unsigned index);

    // True for a PangoFontFamily that is monospace, and for a PangoFontFace whose family is; false
    // for anything else, a null pointer included. The font dialog's filter calls it.
    static bool is_monospace_item(gpointer item);

    // The font shown (greyed out) while the setting holds no font of its own, and the one the
    // button switches to first when the system font box is unchecked.
    static const char* default_font_text();

    // The controls (borrowed), for the tests.
    GtkWidget* colour_dropdown() const { return colour_; }
    GtkWidget* language_dropdown() const { return language_; }
    GtkWidget* highlight_check() const { return highlight_; }
    GtkWidget* system_font_check() const { return system_font_; }
    GtkWidget* font_button() const { return font_button_; }
    GtkWidget* maximized_check() const { return maximized_; }
    GtkWidget* width_spin() const { return width_; }
    GtkWidget* height_spin() const { return height_; }
    GtkWidget* use_size_button() const { return use_size_; }

protected:
    void show_settings(const EditorSettings& settings) override;

private:
    void add_language_row();
    GtkWidget* build_font_button();
    // Makes the font button show `text` (a Pango font description, never empty).
    void show_font(const std::string& text);
    // The font button's description as text, in Pango's own form.
    std::string font_text() const;
    // Enables the font button exactly when the system font box is not checked.
    void update_font_sensitivity();
    // The box beside "Start maximized": the two number boxes, "x", "pixels" and the button.
    // Floating.
    GtkWidget* build_size_row();
    // The button "Use current size": puts size_ into the two number boxes; nothing without a size.
    void use_current_size();

    GtkWidget* grid_ = nullptr; // the widgets are borrowed; the page's widget owns them
    GtkWidget* colour_ = nullptr;
    GtkWidget* language_ = nullptr;
    GtkWidget* highlight_ = nullptr;
    GtkWidget* system_font_ = nullptr;
    GtkWidget* font_button_ = nullptr;
    GtkWidget* maximized_ = nullptr;
    GtkWidget* width_ = nullptr;
    GtkWidget* height_ = nullptr;
    GtkWidget* use_size_ = nullptr;
    // The main window's size of the last show_window_size(); nothing at first.
    std::optional<WindowSize> size_;
    // The font text of the last show_settings() and what the button made of it, so that a font the
    // person did not touch is stored exactly as it was read, not in Pango's spelling of it.
    std::string shown_text_;
    std::string shown_canonical_;
    std::vector<gtkx::SignalConnection> signals_;
};

} // namespace vermilion::ui
