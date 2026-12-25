// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Editor tab: lays out its drop-downs and check boxes and maps them to the settings.

#include "ui/settings_page_editor.h"

#include <algorithm>
#include <utility>

#include "core/editor_program.h"
#include "core/translate.h"
#include "ui/settings_page_layout.h"

namespace vermilion::ui {

unsigned EditorSettingsPage::tab_width_index(int width) {
    return width == 8 ? 1U : 0U;
}

int EditorSettingsPage::tab_width_at(unsigned index) {
    return index == 1 ? 8 : 4;
}

EditorSettingsPage::EditorSettingsPage(std::vector<std::string> languages)
    : languages_(std::move(languages)) {
    grid_ = settings_grid(); // floating; the window's notebook takes it over
    const char* const widths[] = {"4", "8", nullptr};
    dropdown_ = gtk_drop_down_new_from_strings(widths); // floating; the grid takes it over
    add_row(GTK_GRID(grid_), settings_label(tr("_Tab width:"), dropdown_), dropdown_);
    const char* const styles[] = {tr("Spaces"), tr("Tabs"), nullptr};
    indent_with_ = gtk_drop_down_new_from_strings(styles); // floating; the grid takes it over
    add_row(GTK_GRID(grid_), settings_label(tr("Indent _with:"), indent_with_), indent_with_);
    auto_indent_ =
        gtk_check_button_new_with_mnemonic(tr("Auto-_indent")); // floating; the grid takes it over
    settings_grid_wide_row(GTK_GRID(grid_), auto_indent_);
    brackets_ = gtk_check_button_new_with_mnemonic(
        tr("_Matching brackets")); // floating; the grid takes it over
    settings_grid_wide_row(GTK_GRID(grid_), brackets_);
    add_typewriter_rows();
    add_spelling_rows();

    for (GtkWidget* dropdown : {dropdown_, indent_with_}) {
        signals_.push_back(gtkx::connect<void(GObject*, GParamSpec*)>(
            dropdown, "notify::selected", [this](GObject*, GParamSpec*) { notify_changed(); }));
    }
    for (GtkWidget* check : {auto_indent_, brackets_, typewriter_, typewriter_click_, spelling_,
                             vermilion_words_, personal_words_}) {
        signals_.push_back(gtkx::connect<void(GtkCheckButton*)>(
            check, "toggled", [this](GtkCheckButton*) { notify_changed(); }));
    }
}

// Both boxes are floating; the grid takes them over.
void EditorSettingsPage::add_typewriter_rows() {
    typewriter_ = gtk_check_button_new_with_mnemonic(tr("T_ypewriter mode"));
    settings_grid_wide_row(GTK_GRID(grid_), typewriter_);
    typewriter_click_ = gtk_check_button_new_with_mnemonic(tr("Centre on a clic_k"));
    settings_grid_wide_row(GTK_GRID(grid_), typewriter_click_);
    g_object_bind_property(typewriter_, "active", typewriter_click_, "sensitive",
                           G_BINDING_SYNC_CREATE);
}

// Every widget made here is floating; the grid takes it over.
void EditorSettingsPage::add_spelling_rows() {
    spelling_ = gtk_check_button_new_with_mnemonic(tr("Check _spelling"));
    settings_grid_wide_row(GTK_GRID(grid_), spelling_);
    if (languages_.empty()) {
        no_dictionary_ = gtk_label_new(tr(kNoDictionary));
        add_row(GTK_GRID(grid_), gtk_label_new(tr("Language:")), no_dictionary_);
    } else {
        language_names_ = gtk_string_list_new(nullptr); // the drop-down takes it over
        gtk_string_list_append(language_names_, tr(kSystemLanguage));
        for (const std::string& tag : languages_) {
            gtk_string_list_append(language_names_, tag.c_str());
        }
        language_ = gtk_drop_down_new(G_LIST_MODEL(language_names_), nullptr);
        add_row(GTK_GRID(grid_), settings_label(tr("_Language:"), language_), language_);
        signals_.push_back(gtkx::connect<void(GObject*, GParamSpec*)>(
            language_, "notify::selected", [this](GObject*, GParamSpec*) { notify_changed(); }));
    }
    vermilion_words_ = gtk_check_button_new_with_mnemonic(
        fill(tr("_{program}'s word list"), {{"program", program().short_name}}).c_str());
    settings_grid_wide_row(GTK_GRID(grid_), vermilion_words_);
    personal_words_ = gtk_check_button_new_with_mnemonic(tr("_Personal word list"));
    settings_grid_wide_row(GTK_GRID(grid_), personal_words_);
}

void EditorSettingsPage::show_settings(const EditorSettings& settings) {
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown_), tab_width_index(settings.tab_width));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(indent_with_),
                               settings.indent_with == IndentStyle::Tabs ? 1U : 0U);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(auto_indent_), settings.auto_indent);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(brackets_), settings.highlight_matching_brackets);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(typewriter_), settings.typewriter_mode);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(typewriter_click_), settings.typewriter_click);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(spelling_), settings.check_spelling);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(vermilion_words_),
                                settings.spelling_vermilion_words);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(personal_words_),
                                settings.spelling_personal_words);
    if (language_ == nullptr) {
        kept_language_ = settings.spelling_language;
        return;
    }
    const std::string& wanted = settings.spelling_language;
    auto found = std::find(languages_.begin(), languages_.end(), wanted);
    if (!wanted.empty() && found == languages_.end()) {
        languages_.push_back(wanted); // not installed: kept, shown at the end
        gtk_string_list_append(language_names_, wanted.c_str());
        found = languages_.end() - 1;
    }
    const auto index = wanted.empty() ? 0 : 1 + (found - languages_.begin());
    gtk_drop_down_set_selected(GTK_DROP_DOWN(language_), static_cast<guint>(index));
}

void EditorSettingsPage::store(EditorSettings& settings) const {
    settings.tab_width = tab_width_at(gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown_)));
    settings.indent_with = gtk_drop_down_get_selected(GTK_DROP_DOWN(indent_with_)) == 1
                               ? IndentStyle::Tabs
                               : IndentStyle::Spaces;
    settings.auto_indent = gtk_check_button_get_active(GTK_CHECK_BUTTON(auto_indent_)) != FALSE;
    settings.highlight_matching_brackets =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(brackets_)) != FALSE;
    settings.typewriter_mode = gtk_check_button_get_active(GTK_CHECK_BUTTON(typewriter_)) != FALSE;
    settings.typewriter_click =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(typewriter_click_)) != FALSE;
    settings.check_spelling = gtk_check_button_get_active(GTK_CHECK_BUTTON(spelling_)) != FALSE;
    settings.spelling_vermilion_words =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(vermilion_words_)) != FALSE;
    settings.spelling_personal_words =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(personal_words_)) != FALSE;
    if (language_ == nullptr) {
        settings.spelling_language = kept_language_;
        return;
    }
    const guint index = gtk_drop_down_get_selected(GTK_DROP_DOWN(language_));
    settings.spelling_language =
        index == 0 || index > languages_.size() ? std::string() : languages_[index - 1];
}

} // namespace vermilion::ui
