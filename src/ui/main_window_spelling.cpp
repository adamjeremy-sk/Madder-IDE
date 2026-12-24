// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// MainWindow and spell checking: the checker's options from Settings, Tools > Check Spelling and
// the next and previous misspelt word (F7, Shift+F7).

#include <glib.h>

#include <string>
#include <vector>

#include "core/editor_settings.h"
#include "core/translate.h"
#include "ui/main_window.h"
#include "ui/spell_commands.h"

namespace vermilion::ui {

std::vector<std::string> MainWindow::language_names() {
    std::vector<std::string> names;
    for (const char* const* name = g_get_language_names(); *name != nullptr; ++name) {
        names.emplace_back(*name);
    }
    return names;
}

// Before the first page is made, so every page has its adapter and menu.
void MainWindow::start_spelling() {
    apply_spelling(load_settings(settings_));
    tabs_.set_spell_checker(&spell_);
}

void MainWindow::apply_spelling(const EditorSettings& settings) {
    spell_.set_options(spell_options_of(settings));
}

void MainWindow::set_check_spelling(bool on) {
    SpellAdapter* spelling = tabs_.active_spelling(); // borrowed
    if (spelling != nullptr) {
        spelling->set_checking(on);
    }
    update_state();
}

void MainWindow::next_misspelt(bool forward) {
    SpellAdapter* spelling = tabs_.active_spelling(); // borrowed
    EditorPage* editor = tabs_.active_editor();       // borrowed
    if (spelling == nullptr || editor == nullptr || !spelling->checking()) {
        return;
    }
    if (!select_misspelt(GTK_TEXT_VIEW(editor->view()), *spelling, forward)) {
        status_.show_message(tr(kNoMisspeltWords));
    }
}

void MainWindow::update_spelling_state() {
    SpellAdapter* spelling = tabs_.active_spelling(); // borrowed
    const bool checking = spelling != nullptr && spelling->checking();
    set_enabled("check-spelling", spelling != nullptr);
    set_enabled("next-misspelt", checking);
    set_enabled("previous-misspelt", checking);
    GAction* check = g_action_map_lookup_action(G_ACTION_MAP(window_), "check-spelling");
    if (check != nullptr) {
        g_simple_action_set_state(G_SIMPLE_ACTION(check), g_variant_new_boolean(checking));
    }
}

} // namespace vermilion::ui
