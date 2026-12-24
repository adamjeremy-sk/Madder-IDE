// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The spelling part of an editor page's right-click menu: corrections, the Add entries, Ignore
// All and the document's language.

#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

#include "core/translate.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/spell_adapter.h"
#include "ui/spell_checker.h"

namespace vermilion::ui {

// The view's extra menu (gtk_text_view_set_extra_menu), filled at each right-click for the place
// clicked (a press of the secondary button, seen before the view's own; the cursor goes there
// unless the place is inside the selection) or, from the keyboard (Shift+F10, the Menu key), for
// the cursor. While the document is checked, it holds:
// - on a misspelt word: up to five corrections (or "No corrections"); then "Add to Vermilion's
//   Dictionary" ("Add to Project Dictionary" in a project) while that list's box is ticked, "Add
//   to Personal Dictionary" while that one's is, and "Ignore All";
// - always: the submenu "Language" with "Default" (the language of Settings) and each installed
//   dictionary, the document's own checked; "No dictionary is installed" when there is none.
// Its actions are the view's group "spell": correct (the word, replaced as one edit that Undo
// takes back), add-vermilion, add-personal, ignore-all, and language (a state of the tag).
// Main thread only. Not copyable.
class SpellMenu {
public:
    // `view`, `adapter` and `checker` are borrowed and outlive the menu. `message` shows a line on
    // the status bar (a failed Add).
    SpellMenu(GtkWidget* view, SpellAdapter& adapter, SpellChecker& checker,
              std::function<void(const std::string&)> message);
    ~SpellMenu();

    SpellMenu(const SpellMenu&) = delete;
    SpellMenu& operator=(const SpellMenu&) = delete;

    // Fills the menu for the place `at`: what a right-click there shows.
    void prepare(const GtkTextIter& at);

    // The menu's model and its actions (borrowed), for the tests.
    GMenuModel* model() const { return G_MENU_MODEL(menu_.get()); }
    GActionGroup* actions() const { return G_ACTION_GROUP(actions_.get()); }
    // The right-click gesture and the key controller on the view (borrowed), for the tests.
    GtkEventController* click_controller() const { return click_; }
    GtkEventController* key_controller() const { return keys_; }

    // The labels of the Add entries.
    static constexpr const char* kAddVermilion = tr_later("Add to Vermilion's Dictionary");
    static constexpr const char* kAddProject = tr_later("Add to Project Dictionary");
    static constexpr const char* kAddPersonal = tr_later("Add to Personal Dictionary");

private:
    friend struct SpellMenuActions; // the C handlers of the group "spell"

    void correct(const std::string& correction);
    void add_vermilion();
    void add_personal();
    void ignore_all();
    void choose_language(const std::string& tag);
    void fill_word_sections();
    void fill_language_section();

    GtkWidget* view_; // borrowed; the page owns it
    SpellAdapter& adapter_;
    SpellChecker& checker_;
    std::function<void(const std::string&)> message_;
    gtkx::ObjectPtr<GMenu> menu_;      // the view holds a reference too
    gtkx::ObjectPtr<GMenu> languages_; // the submenu "Language", filled again when they change
    std::vector<std::string> listed_;  // the dictionaries it lists
    bool language_shown_ = false;      // it is the last section of menu_
    gtkx::ObjectPtr<GSimpleActionGroup> actions_; // the view holds a reference too
    GtkTextMark* word_start_ = nullptr;           // owned by the buffer: the word prepared for
    GtkTextMark* word_end_ = nullptr;
    std::string word_; // the misspelt word prepared for; empty when the place is in none
    GtkEventController* click_ = nullptr; // borrowed; the view owns its controllers
    GtkEventController* keys_ = nullptr;
    gtkx::SignalConnection pressed_;
    gtkx::SignalConnection key_;
};

} // namespace vermilion::ui
