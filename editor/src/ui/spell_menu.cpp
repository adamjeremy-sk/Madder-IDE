// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellMenu: the right-click menu's spelling entries, filled for the place clicked, and their
// actions.

#include "ui/spell_menu.h"

#include <utility>
#include <vector>

#include "core/editor_program.h"
#include "core/translate.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

SpellMenu* self(gpointer data) {
    return static_cast<SpellMenu*>(data);
}

// A label shown as it is written: a menu reads an underscore as the mark of an access key.
std::string shown(const std::string& text) {
    std::string out;
    for (const char c : text) {
        out += c;
        if (c == '_') {
            out += '_';
        }
    }
    return out;
}

// Appends an item of `action` with the string `target` to `menu`.
void append_target(GMenu* menu, const std::string& label, const char* action,
                   const std::string& target) {
    auto item = gtkx::ObjectPtr<GMenuItem>::adopt(g_menu_item_new(shown(label).c_str(), nullptr));
    g_menu_item_set_action_and_target_value(item.get(), action,
                                            g_variant_new_string(target.c_str()));
    g_menu_append_item(menu, item.get());
}

} // namespace

// The handlers of the group "spell" (C callbacks, so they are friends by name only).
struct SpellMenuActions {
    static void correct(GSimpleAction*, GVariant* parameter, gpointer data) {
        self(data)->correct(g_variant_get_string(parameter, nullptr));
    }
    static void add_vermilion(GSimpleAction*, GVariant*, gpointer data) {
        self(data)->add_vermilion();
    }
    static void add_personal(GSimpleAction*, GVariant*, gpointer data) {
        self(data)->add_personal();
    }
    static void ignore_all(GSimpleAction*, GVariant*, gpointer data) { self(data)->ignore_all(); }
    static void language(GSimpleAction* action, GVariant* parameter, gpointer data) {
        self(data)->choose_language(g_variant_get_string(parameter, nullptr));
        g_simple_action_set_state(action, parameter);
    }
};

// The menu and the group from _new are adopted here; the view takes references of its own. The
// two event controllers belong to the view, which frees them.
SpellMenu::SpellMenu(GtkWidget* view, SpellAdapter& adapter, SpellChecker& checker,
                     std::function<void(const std::string&)> message)
    : view_(view), adapter_(adapter), checker_(checker), message_(std::move(message)),
      menu_(gtkx::ObjectPtr<GMenu>::adopt(g_menu_new())),
      languages_(gtkx::ObjectPtr<GMenu>::adopt(g_menu_new())),
      actions_(gtkx::ObjectPtr<GSimpleActionGroup>::adopt(g_simple_action_group_new())) {
    static const GActionEntry kEntries[] = {
        {"correct", SpellMenuActions::correct, "s", nullptr, nullptr, {0, 0, 0}},
        {"add-vermilion", SpellMenuActions::add_vermilion, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"add-personal", SpellMenuActions::add_personal, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"ignore-all", SpellMenuActions::ignore_all, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"language", SpellMenuActions::language, "s", "''", nullptr, {0, 0, 0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(actions_.get()), kEntries, G_N_ELEMENTS(kEntries),
                                    this);
    gtk_widget_insert_action_group(view_, "spell", G_ACTION_GROUP(actions_.get()));
    gtk_text_view_set_extra_menu(GTK_TEXT_VIEW(view_), G_MENU_MODEL(menu_.get()));

    GtkGesture* click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_SECONDARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
    pressed_ = gtkx::connect<void(GtkGestureClick*, gint, gdouble, gdouble)>(
        click, "pressed", [this](GtkGestureClick*, gint, gdouble x, gdouble y) {
            int buffer_x = 0;
            int buffer_y = 0;
            gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(view_), GTK_TEXT_WINDOW_WIDGET,
                                                  static_cast<int>(x), static_cast<int>(y),
                                                  &buffer_x, &buffer_y);
            GtkTextIter at;
            gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(view_), &at, buffer_x, buffer_y);
            GtkTextBuffer* text = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view_)); // borrowed
            GtkTextIter start;
            GtkTextIter end;
            if (!gtk_text_buffer_get_selection_bounds(text, &start, &end) ||
                !gtk_text_iter_in_range(&at, &start, &end)) {
                gtk_text_buffer_place_cursor(text, &at);
            }
            prepare(at);
        });
    gtk_widget_add_controller(view_, GTK_EVENT_CONTROLLER(click));
    click_ = GTK_EVENT_CONTROLLER(click);

    GtkEventController* keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    key_ = gtkx::connect<gboolean(GtkEventControllerKey*, guint, guint, GdkModifierType)>(
        keys, "key-pressed",
        [this](GtkEventControllerKey*, guint keyval, guint, GdkModifierType state) -> gboolean {
            if (keyval == GDK_KEY_Menu || (keyval == GDK_KEY_F10 && (state & GDK_SHIFT_MASK))) {
                GtkTextBuffer* text = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view_)); // borrowed
                GtkTextIter cursor;
                gtk_text_buffer_get_iter_at_mark(text, &cursor, gtk_text_buffer_get_insert(text));
                prepare(cursor);
            }
            return FALSE; // the view opens its menu as usual
        });
    gtk_widget_add_controller(view_, keys);
    keys_ = keys;
}

SpellMenu::~SpellMenu() {
    pressed_.disconnect();
    key_.disconnect();
    gtk_widget_remove_controller(view_, click_);
    gtk_widget_remove_controller(view_, keys_);
    gtk_text_view_set_extra_menu(GTK_TEXT_VIEW(view_), nullptr);
    gtk_widget_insert_action_group(view_, "spell", nullptr);
    GtkTextBuffer* text = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view_)); // borrowed
    if (word_start_ != nullptr) {
        gtk_text_buffer_delete_mark(text, word_start_);
        gtk_text_buffer_delete_mark(text, word_end_);
    }
}

// GTK builds the menu's window once and brings it up to date. A submenu that goes leaves its page
// there, and the same submenu put in again adds a second one, so "Language" stays in its place and
// only what stands above it changes.
void SpellMenu::prepare(const GtkTextIter& at) {
    word_.clear();
    if (!adapter_.checking()) {
        g_menu_remove_all(menu_.get());
        language_shown_ = false;
        return;
    }
    while (g_menu_model_get_n_items(G_MENU_MODEL(menu_.get())) > (language_shown_ ? 1 : 0)) {
        g_menu_remove(menu_.get(), 0);
    }
    GtkTextIter start;
    GtkTextIter end;
    if (adapter_.misspelt_at(at, &start, &end)) {
        GtkTextBuffer* text = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view_)); // borrowed
        if (word_start_ == nullptr) {
            word_start_ = gtk_text_buffer_create_mark(text, nullptr, &start, TRUE);
            word_end_ = gtk_text_buffer_create_mark(text, nullptr, &end, FALSE);
        } else {
            gtk_text_buffer_move_mark(text, word_start_, &start);
            gtk_text_buffer_move_mark(text, word_end_, &end);
        }
        word_ = gtkx::take_string(gtk_text_iter_get_slice(&start, &end));
        fill_word_sections();
    }
    fill_language_section();
}

void SpellMenu::fill_word_sections() {
    auto fixes = gtkx::ObjectPtr<GMenu>::adopt(g_menu_new());
    const std::vector<std::string> corrections = checker_.corrections(word_, adapter_.language());
    for (const std::string& correction : corrections) {
        append_target(fixes.get(), correction, "spell.correct", correction);
    }
    if (corrections.empty()) {
        g_menu_append(fixes.get(), tr("No corrections"),
                      "spell.none"); // no such action: greyed out
    }
    g_menu_insert_section(menu_.get(), 0, nullptr, G_MENU_MODEL(fixes.get()));
    auto adds = gtkx::ObjectPtr<GMenu>::adopt(g_menu_new());
    if (checker_.options().vermilion_words) {
        g_menu_append(adds.get(),
                      fill(tr(checker_.in_project() ? kAddProject : kAddVermilion),
                           {{"program", program().short_name}})
                          .c_str(),
                      "spell.add-vermilion");
    }
    if (checker_.options().personal_words) {
        g_menu_append(adds.get(), tr(kAddPersonal), "spell.add-personal");
    }
    g_menu_append(adds.get(), tr("Ignore All"), "spell.ignore-all");
    g_menu_insert_section(menu_.get(), 1, nullptr, G_MENU_MODEL(adds.get()));
}

void SpellMenu::fill_language_section() {
    const std::vector<std::string>& installed = checker_.languages();
    if (g_menu_model_get_n_items(G_MENU_MODEL(languages_.get())) == 0 || installed != listed_) {
        g_menu_remove_all(languages_.get());
        if (installed.empty()) {
            g_menu_append(languages_.get(), tr("No dictionary is installed"), "spell.none");
        } else {
            append_target(languages_.get(), tr("Default"), "spell.language", "");
            for (const std::string& tag : installed) {
                append_target(languages_.get(), tag, "spell.language", tag);
            }
        }
        listed_ = installed;
    }
    GAction* language = g_action_map_lookup_action(G_ACTION_MAP(actions_.get()), "language");
    g_simple_action_set_state(G_SIMPLE_ACTION(language),
                              g_variant_new_string(adapter_.own_language().c_str()));
    if (language_shown_) {
        return;
    }
    auto section = gtkx::ObjectPtr<GMenu>::adopt(g_menu_new());
    g_menu_append_submenu(section.get(), tr("Language"), G_MENU_MODEL(languages_.get()));
    g_menu_append_section(menu_.get(), nullptr, G_MENU_MODEL(section.get()));
    language_shown_ = true;
}

// One edit, which Undo takes back whole.
void SpellMenu::correct(const std::string& correction) {
    if (word_.empty() || word_start_ == nullptr ||
        gtk_text_view_get_editable(GTK_TEXT_VIEW(view_)) == FALSE) {
        return;
    }
    GtkTextBuffer* text = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view_)); // borrowed
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_mark(text, &start, word_start_);
    gtk_text_buffer_get_iter_at_mark(text, &end, word_end_);
    gtk_text_buffer_begin_user_action(text);
    gtk_text_buffer_delete(text, &start, &end);
    gtk_text_buffer_insert(text, &start, correction.c_str(), static_cast<int>(correction.size()));
    gtk_text_buffer_end_user_action(text);
    word_.clear();
}

void SpellMenu::add_vermilion() {
    if (word_.empty()) {
        return;
    }
    const Status added = checker_.add_to_vermilion(word_);
    if (!added.is_ok() && message_) {
        message_(added.error().message);
    }
}

void SpellMenu::add_personal() {
    if (!word_.empty()) {
        checker_.add_to_personal(word_, adapter_.language());
    }
}

void SpellMenu::ignore_all() {
    if (!word_.empty()) {
        checker_.ignore_all(word_);
    }
}

void SpellMenu::choose_language(const std::string& tag) {
    adapter_.set_language(tag);
}

} // namespace vermilion::ui
