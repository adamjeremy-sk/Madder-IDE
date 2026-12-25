// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Editor tab of the Settings window: the width of a tab, auto-indent, bracket shading and spell
// checking.

#pragma once

#include <gtk/gtk.h>

#include <string>
#include <vector>

#include "core/editor_settings.h"
#include "core/translate.h"
#include "ui/gtkx/signal.h"
#include "ui/settings_page.h"

namespace vermilion::ui {

// The fields of EditorSettings that change how a document is edited, in two columns (M2.8): the row
// "Tab width:" with a drop-down of "4" and "8", "Indent with:" with "Spaces" and "Tabs" (what the
// Tab key types in a text that is not indented yet), then the check boxes "Auto-indent" and
// "Matching brackets", each alone on its row. Then the check boxes "Typewriter mode"
// (typewriter_mode) and "Centre on a click" (typewriter_click), which is greyed out while the first
// is off. Then spell checking (LB-34): the check box "Check spelling" (check_spelling), the row
// "Language:" with a drop-down of "System" and each installed dictionary (spelling_language; a
// language of the settings that is not installed is added at the end, so it is kept), or the words
// "No dictionary is installed" when there is none, and the check boxes "Vermilion's word list" and
// "Personal word list" (spelling_vermilion_words, spelling_personal_words). No notes and short
// labels: the manual says what they do.
class EditorSettingsPage : public SettingsPage {
public:
    // `languages`: the installed dictionaries (SpellChecker::languages()).
    explicit EditorSettingsPage(std::vector<std::string> languages = {});

    GtkWidget* widget() const override { return grid_; }
    void store(EditorSettings& settings) const override;

    // Where each width stands in the drop-down: 4 is 0 and 8 is 1; any other width gives 0.
    static unsigned tab_width_index(int width);
    // The inverse: 1 gives 8; any other index gives 4.
    static int tab_width_at(unsigned index);

    // The label of the first entry of the language drop-down: the system's language ("").
    static constexpr const char* kSystemLanguage = tr_later("System");
    // What the Language row says when Enchant finds no dictionary.
    static constexpr const char* kNoDictionary = tr_later("No dictionary is installed");

    // The controls (borrowed), for the tests; language_dropdown() is null without a dictionary and
    // no_dictionary_label() null with one.
    GtkWidget* tab_width_dropdown() const { return dropdown_; }
    GtkWidget* indent_with_dropdown() const { return indent_with_; }
    GtkWidget* auto_indent_check() const { return auto_indent_; }
    GtkWidget* brackets_check() const { return brackets_; }
    GtkWidget* typewriter_check() const { return typewriter_; }
    GtkWidget* typewriter_click_check() const { return typewriter_click_; }
    GtkWidget* spelling_check() const { return spelling_; }
    GtkWidget* language_dropdown() const { return language_; }
    GtkWidget* no_dictionary_label() const { return no_dictionary_; }
    GtkWidget* vermilion_words_check() const { return vermilion_words_; }
    GtkWidget* personal_words_check() const { return personal_words_; }

protected:
    void show_settings(const EditorSettings& settings) override;

private:
    void add_typewriter_rows();
    void add_spelling_rows();

    std::vector<std::string> languages_; // the drop-down's entries after "System"
    std::string kept_language_;          // a language of the settings that is not installed
    GtkWidget* grid_ = nullptr;          // the widgets are borrowed; the page's widget owns them
    GtkWidget* dropdown_ = nullptr;
    GtkWidget* indent_with_ = nullptr;
    GtkWidget* auto_indent_ = nullptr;
    GtkWidget* brackets_ = nullptr;
    GtkWidget* typewriter_ = nullptr;
    GtkWidget* typewriter_click_ = nullptr;
    GtkWidget* spelling_ = nullptr;
    GtkWidget* language_ = nullptr;
    GtkStringList* language_names_ = nullptr; // borrowed; the drop-down owns its model
    GtkWidget* no_dictionary_ = nullptr;
    GtkWidget* vermilion_words_ = nullptr;
    GtkWidget* personal_words_ = nullptr;
    std::vector<gtkx::SignalConnection> signals_;
};

} // namespace vermilion::ui
