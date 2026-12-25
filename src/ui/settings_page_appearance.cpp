// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Appearance tab: lays out its controls in two columns and maps them to the settings.

#include "ui/settings_page_appearance.h"

#include <pango/pango.h>

#include <cstddef>
#include <string>
#include <vector>

#include "core/languages.h"
#include "core/settings_keys.h"
#include "core/translate.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/settings_page_layout.h"

namespace vermilion::ui {
namespace {

constexpr double kSizeStep = 10.0;
constexpr double kSizePageStep = 100.0;
constexpr const char* kIssuesAddress =
    "https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new";

// The text of `raw` (an empty string for null), then `g_free(raw)`. Used for the result of
// pango_font_description_to_string, which the caller owns.
std::string take_text(char* raw) {
    std::string text = raw == nullptr ? std::string() : std::string(raw);
    g_free(raw);
    return text;
}

// The function of a GtkCustomFilter (GtkCustomFilterFunc): keep the item only when it is monospace.
gboolean accept_font_item(gpointer item, gpointer) {
    return AppearancePage::is_monospace_item(item) ? TRUE : FALSE;
}

// A floating number box for whole pixels, running from `lowest` to `highest`.
GtkWidget* size_spin(int lowest, int highest) {
    GtkWidget* spin = gtk_spin_button_new_with_range(lowest, highest,
                                                     kSizeStep); // floating; the row takes it over
    gtk_spin_button_set_increments(GTK_SPIN_BUTTON(spin), kSizeStep, kSizePageStep);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(spin), TRUE);
    return spin;
}

} // namespace

unsigned AppearancePage::colour_mode_index(ColourMode mode) {
    switch (mode) {
    case ColourMode::System:
        return 0;
    case ColourMode::ClassicSystem:
        return 1;
    case ColourMode::StandardLight:
        return 2;
    case ColourMode::Light:
        return 3;
    case ColourMode::StandardDark:
        return 4;
    case ColourMode::Dark:
        return 5;
    }
    return 0;
}

ColourMode AppearancePage::colour_mode_at(unsigned index) {
    switch (index) {
    case 1:
        return ColourMode::ClassicSystem;
    case 2:
        return ColourMode::StandardLight;
    case 3:
        return ColourMode::Light;
    case 4:
        return ColourMode::StandardDark;
    case 5:
        return ColourMode::Dark;
    default:
        return ColourMode::System;
    }
}

bool AppearancePage::is_monospace_item(gpointer item) {
    if (item == nullptr) {
        return false;
    }
    if (PANGO_IS_FONT_FAMILY(item)) {
        return pango_font_family_is_monospace(PANGO_FONT_FAMILY(item)) != FALSE;
    }
    if (PANGO_IS_FONT_FACE(item)) {
        PangoFontFamily* family =
            pango_font_face_get_family(PANGO_FONT_FACE(item)); // borrowed; may be null
        return family != nullptr && pango_font_family_is_monospace(family) != FALSE;
    }
    return false;
}

const char* AppearancePage::default_font_text() {
    return settings::kFontFirstChoice;
}

// The names are those that the speakers use, in every language, so that anyone finds their own.
void AppearancePage::add_language_row() {
    std::vector<const char*> names{tr("System")};
    for (const Language& language : kLanguages) {
        names.push_back(language.name);
    }
    names.push_back(nullptr);
    language_ = gtk_drop_down_new_from_strings(names.data()); // floating; the grid takes it over
    GtkWidget* row = language_;
    if (translated()) { // no speaker of the language may have read its texts yet (2026-12-24)
        row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, kSettingsSpacing); // floating
        gtk_box_append(GTK_BOX(row), language_);
        gtk_box_append(GTK_BOX(row), gtk_link_button_new_with_label(
                                         kIssuesAddress, tr("Report a wrong translation")));
    }
    add_row(GTK_GRID(grid_), settings_label(tr("_Language:"), language_), row);
}

unsigned AppearancePage::language_index(const std::string& id) {
    for (std::size_t i = 0; i < kLanguages.size(); ++i) {
        if (id == kLanguages[i].id) {
            return static_cast<unsigned>(i + 1);
        }
    }
    return 0;
}

std::string AppearancePage::language_at(unsigned index) {
    return index >= 1 && index <= kLanguages.size() ? kLanguages[index - 1].id : "";
}

AppearancePage::AppearancePage() {
    grid_ = settings_grid(); // floating; the window's notebook takes it over

    const char* const modes[] = {
        tr("System"), tr("Classic System"), tr("Light"), tr("Classic Light"),
        tr("Dark"),   tr("Classic Dark"),   nullptr};
    colour_ = gtk_drop_down_new_from_strings(modes); // floating; the grid takes it over
    add_row(GTK_GRID(grid_), settings_label(tr("_Theme:"), colour_), colour_);
    add_language_row();
    highlight_ = gtk_check_button_new_with_mnemonic(tr("_Highlight current line")); // floating
    settings_grid_wide_row(GTK_GRID(grid_), highlight_);
    system_font_ = gtk_check_button_new_with_mnemonic(tr("Use _system font")); // floating
    font_button_ = build_font_button(); // floating; the grid takes it over
    add_row(GTK_GRID(grid_), system_font_, font_button_);
    maximized_ = gtk_check_button_new_with_mnemonic(tr("Start ma_ximized")); // floating
    add_row(GTK_GRID(grid_), maximized_, build_size_row());

    for (GtkWidget* dropdown : {colour_, language_}) {
        signals_.push_back(gtkx::connect<void(GObject*, GParamSpec*)>(
            dropdown, "notify::selected", [this](GObject*, GParamSpec*) { notify_changed(); }));
    }
    signals_.push_back(gtkx::connect<void(GtkCheckButton*)>(
        highlight_, "toggled", [this](GtkCheckButton*) { notify_changed(); }));
    signals_.push_back(
        gtkx::connect<void(GtkCheckButton*)>(system_font_, "toggled", [this](GtkCheckButton*) {
            update_font_sensitivity();
            notify_changed();
        }));
    signals_.push_back(gtkx::connect<void(GObject*, GParamSpec*)>(
        font_button_, "notify::font-desc", [this](GObject*, GParamSpec*) { notify_changed(); }));
    signals_.push_back(gtkx::connect<void(GtkCheckButton*)>(
        maximized_, "toggled", [this](GtkCheckButton*) { notify_changed(); }));
    signals_.push_back(gtkx::connect<void(GtkSpinButton*)>(
        width_, "value-changed", [this](GtkSpinButton*) { notify_changed(); }));
    signals_.push_back(gtkx::connect<void(GtkSpinButton*)>(
        height_, "value-changed", [this](GtkSpinButton*) { notify_changed(); }));
    signals_.push_back(gtkx::connect<void(GtkButton*)>(use_size_, "clicked",
                                                       [this](GtkButton*) { use_current_size(); }));
}

GtkWidget* AppearancePage::build_font_button() {
    // gtk_font_dialog_new and gtk_custom_filter_new return full references; the two ObjectPtrs own
    // them. The dialog takes its own reference to the filter, and the button its own to the dialog,
    // so ours go when the two ObjectPtrs end.
    auto dialog = gtkx::ObjectPtr<GtkFontDialog>::adopt(gtk_font_dialog_new());
    gtk_font_dialog_set_title(dialog.get(), tr("Editor font"));
    auto filter = gtkx::ObjectPtr<GtkCustomFilter>::adopt(
        gtk_custom_filter_new(&accept_font_item, nullptr, nullptr));
    gtk_font_dialog_set_filter(dialog.get(), GTK_FILTER(filter.get()));
    GtkWidget* button = gtk_font_dialog_button_new(nullptr); // floating; the row takes it over
    gtk_font_dialog_button_set_dialog(GTK_FONT_DIALOG_BUTTON(button), dialog.get());
    return button;
}

GtkWidget* AppearancePage::build_size_row() {
    width_ = size_spin(settings::kWindowWidthMin, settings::kWindowWidthMax);
    height_ = size_spin(settings::kWindowHeightMin, settings::kWindowHeightMax);
    use_size_ =
        gtk_button_new_with_mnemonic(tr("Use c_urrent size")); // floating; the row takes it over
    gtk_widget_set_sensitive(use_size_, FALSE);
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, kSettingsSpacing); // floating
    gtk_box_append(GTK_BOX(row), width_);
    gtk_box_append(GTK_BOX(row), gtk_label_new(tr("x")));
    gtk_box_append(GTK_BOX(row), height_);
    gtk_box_append(GTK_BOX(row), gtk_label_new(tr("pixels")));
    gtk_box_append(GTK_BOX(row), use_size_);
    return row;
}

void AppearancePage::show_font(const std::string& text) {
    PangoFontDescription* description = pango_font_description_from_string(text.c_str());
    gtk_font_dialog_button_set_font_desc(GTK_FONT_DIALOG_BUTTON(font_button_),
                                         description); // the button copies it
    pango_font_description_free(description);
}

std::string AppearancePage::font_text() const {
    const PangoFontDescription* description =
        gtk_font_dialog_button_get_font_desc(GTK_FONT_DIALOG_BUTTON(font_button_)); // borrowed
    if (description == nullptr) {
        return settings::kFontFirstChoice;
    }
    return take_text(pango_font_description_to_string(description));
}

void AppearancePage::update_font_sensitivity() {
    const bool system = gtk_check_button_get_active(GTK_CHECK_BUTTON(system_font_)) != FALSE;
    gtk_widget_set_sensitive(font_button_, system ? FALSE : TRUE);
}

void AppearancePage::show_window_size(const std::optional<WindowSize>& size) {
    size_ = size;
    gtk_widget_set_sensitive(use_size_, size_.has_value());
}

void AppearancePage::use_current_size() {
    if (!size_.has_value()) {
        return;
    }
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(width_), size_->width);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(height_), size_->height);
}

void AppearancePage::show_settings(const EditorSettings& settings) {
    gtk_drop_down_set_selected(GTK_DROP_DOWN(colour_), colour_mode_index(settings.colour_mode));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(language_), language_index(settings.language));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(highlight_), settings.highlight_current_line);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(maximized_), settings.start_maximized);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(width_), settings.window_width);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(height_), settings.window_height);
    const bool system = settings.font.empty();
    gtk_check_button_set_active(GTK_CHECK_BUTTON(system_font_), system);
    shown_text_ = system ? std::string() : settings.font;
    show_font(system ? std::string(settings::kFontFirstChoice) : settings.font);
    shown_canonical_ = system ? std::string() : font_text();
    update_font_sensitivity();
}

void AppearancePage::store(EditorSettings& settings) const {
    settings.colour_mode = colour_mode_at(gtk_drop_down_get_selected(GTK_DROP_DOWN(colour_)));
    settings.language = language_at(gtk_drop_down_get_selected(GTK_DROP_DOWN(language_)));
    settings.highlight_current_line =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(highlight_)) != FALSE;
    settings.start_maximized = gtk_check_button_get_active(GTK_CHECK_BUTTON(maximized_)) != FALSE;
    settings.window_width = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(width_));
    settings.window_height = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(height_));
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(system_font_)) != FALSE) {
        settings.font.clear();
        return;
    }
    const std::string current = font_text();
    settings.font = (!shown_text_.empty() && current == shown_canonical_) ? shown_text_ : current;
}

} // namespace vermilion::ui
