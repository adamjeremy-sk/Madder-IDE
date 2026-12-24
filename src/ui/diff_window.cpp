// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the diff window: its actions and keys, the bar above the diff view, its opening size.

#include "ui/diff_window.h"

#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

#include "core/window_size.h"
#include "ui/glib_timer.h"
#include "ui/start_size.h"
#include "ui/window_title.h"

namespace vermilion::ui {
namespace {

DiffWindow* self(gpointer data) {
    return static_cast<DiffWindow*>(data);
}

void on_previous_change(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->view().previous_change();
}

void on_next_change(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->view().next_change();
}

void on_refresh(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->refresh();
}

void on_toggle_folds(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->toggle_folds();
}

void on_find(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->find().open();
}

void on_use_left(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->view().choose(DiffChoice::UseLeft);
}

void on_use_both(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->view().choose(DiffChoice::UseBoth);
}

void on_keep_mine(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->view().choose(DiffChoice::KeepMine);
}

void on_take_back(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->take_back();
}

void on_close(GSimpleAction*, GVariant*, gpointer data) {
    self(data)->close();
}

// The keys of the window's actions, as GTK spells them (the "win." prefix included).
struct DiffKey {
    const char* action;
    const char* accels[2];
};

const DiffKey kKeys[] = {
    {"win.previous-change", {"<Shift>F3", nullptr}},
    {"win.next-change", {"F3", nullptr}},
    {"win.refresh", {"F5", nullptr}},
    {"win.toggle-folds", {"F4", nullptr}},
    {"win.find", {"<Control>f", nullptr}},
    {"win.take-back", {"<Control>z", nullptr}},
    {"win.close", {"Escape", nullptr}},
};

// A bar button: its label, its action and its tooltip.
GtkWidget* bar_button(const char* label, const char* action, const char* tooltip) {
    GtkWidget* button = gtk_button_new_with_label(label);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(button), action);
    gtk_widget_set_tooltip_text(button, tooltip);
    return button;
}

// A bar button of a choice, whose underlined letter with Alt presses it.
GtkWidget* choice_button(const char* label, const char* action, const char* tooltip) {
    GtkWidget* button = gtk_button_new_with_mnemonic(label);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(button), action);
    gtk_widget_set_tooltip_text(button, tooltip);
    gtk_widget_set_visible(button, FALSE);
    return button;
}

// What the frame of the window manager and a panel take of a screen, about, in pixels: GTK tells
// neither.
constexpr int kFrameWidth = 16;
constexpr int kFrameHeight = 80;

std::vector<WindowSize> without_frames(std::vector<WindowSize> screens) {
    for (WindowSize& screen : screens) {
        screen.width -= kFrameWidth;
        screen.height -= kFrameHeight;
    }
    return screens;
}

// The room on the screen that shows the window's parent, or on every screen when that is not known.
std::vector<WindowSize> screens_of(GtkWindow* window) {
    GdkDisplay* display = gtk_widget_get_display(GTK_WIDGET(window)); // borrowed
    GtkWindow* parent = gtk_window_get_transient_for(window);         // borrowed
    GdkSurface* surface =                                             // borrowed
        parent != nullptr ? gtk_native_get_surface(GTK_NATIVE(parent)) : nullptr;
    GdkMonitor* monitor = // borrowed
        surface != nullptr ? gdk_display_get_monitor_at_surface(display, surface) : nullptr;
    if (monitor == nullptr) {
        return without_frames(screen_sizes(display));
    }
    GdkRectangle area;
    gdk_monitor_get_geometry(monitor, &area);
    return without_frames({WindowSize{area.width, area.height}});
}

// The natural size of `widget` along `orientation`, in pixels.
int natural(GtkWidget* widget, GtkOrientation orientation) {
    int size = 0;
    gtk_widget_measure(widget, orientation, -1, nullptr, &size, nullptr, nullptr);
    return size;
}

} // namespace

DiffWindow::DiffWindow(GtkApplication* app, GtkWindow* parent, Host host)
    : window_(GTK_WINDOW(gtk_application_window_new(app))), host_(std::move(host)),
      find_(window_, view_, std::make_unique<GlibTimer>()) {
    gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(window_), FALSE);
    gtk_window_set_title(window_, window_title("Compare").c_str());
    if (parent != nullptr) {
        gtk_window_set_transient_for(window_, parent);
        gtk_window_set_destroy_with_parent(window_, TRUE);
    }
    gtk_widget_add_css_class(GTK_WIDGET(window_), "vm-main");
    gtk_widget_add_css_class(GTK_WIDGET(window_), "vm-diff");
    add_actions(app);
    assemble();
    set_opening_size();
    view_.set_changes_listener([this] { update_changes(); });
    view_.set_current_listener([this] { update_choices(); });
    view_.set_folds_listener([this] {
        find_.folds_changed();
        update_folds();
    });
    update_changes();
    update_folds();
    // Not a button of the bar: those come and go with the changes, and the focus would wander.
    gtk_window_set_focus(window_, view_.right().view());
}

void DiffWindow::present() {
    gtk_window_present(window_);
}

void DiffWindow::refresh() {
    if (host_.refresh) {
        host_.refresh();
    }
}

void DiffWindow::take_back() {
    if (host_.take_back) {
        host_.take_back();
    }
}

void DiffWindow::toggle_folds() {
    view_.show_all_folds(!view_.folds_shown());
}

void DiffWindow::close() {
    gtk_window_destroy(window_);
}

void DiffWindow::add_actions(GtkApplication* app) {
    const GActionEntry entries[] = {
        {"previous-change", on_previous_change, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"next-change", on_next_change, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"refresh", on_refresh, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"toggle-folds", on_toggle_folds, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"find", on_find, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"use-left", on_use_left, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"use-both", on_use_both, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"keep-mine", on_keep_mine, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"take-back", on_take_back, nullptr, nullptr, nullptr, {0, 0, 0}},
        {"close", on_close, nullptr, nullptr, nullptr, {0, 0, 0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(window_), entries, G_N_ELEMENTS(entries), this);
    for (const DiffKey& key : kKeys) {
        gtk_application_set_accels_for_action(app, key.action, key.accels);
    }
}

void DiffWindow::assemble() {
    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(bar, "vm-diff-bar");
    gtk_box_append(GTK_BOX(bar), bar_button("Previous Change", "win.previous-change",
                                            "Previous change (Shift+F3)"));
    gtk_box_append(GTK_BOX(bar), bar_button("Next Change", "win.next-change", "Next change (F3)"));
    choice_buttons_ = {
        choice_button("Use _Left", "win.use-left",
                      "Put the left side's lines in place of the document's (Alt+L)"),
        choice_button("Use _Both", "win.use-both",
                      "Put the left side's lines below the document's (Alt+B)"),
        choice_button("_Keep Mine", "win.keep-mine",
                      "Leave the document's lines as they are: decided (Alt+K)")};
    for (std::size_t i = 0; i < choice_buttons_.size(); ++i) {
        gtk_box_append(GTK_BOX(bar), choice_buttons_[i]);
        // By its letter GTK would show the button pressed for a quarter of a second before it does
        // anything, and drop the letter meanwhile: too slow to go through many places.
        letters_[i] = gtkx::connect<gboolean(GtkWidget*, gboolean)>(
            choice_buttons_[i], "mnemonic-activate", [](GtkWidget* button, gboolean) -> gboolean {
                const char* action = // borrowed
                    gtk_actionable_get_action_name(GTK_ACTIONABLE(button));
                gtk_widget_activate_action(button, action, nullptr);
                return TRUE;
            });
    }
    gtk_box_append(GTK_BOX(bar), bar_button("Refresh", "win.refresh", "Compare again (F5)"));
    fold_button_ = bar_button("Show All", "win.toggle-folds", "Show the unchanged lines (F4)");
    gtk_box_append(GTK_BOX(bar), fold_button_);
    gtk_box_append(GTK_BOX(bar), bar_button("Find", "win.find", "Find text in a pane (Ctrl+F)"));
    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(root), bar);
    gtk_box_append(GTK_BOX(root), view_.widget());
    gtk_window_set_child(window_, root);
}

void DiffWindow::set_opening_size() {
    // Two columns of buttons and numbers of four digits: about what most comparisons have.
    const int width =
        view_.text_width(kDiffOpenColumns) + view_.right().gutter().width_for(9999, 2);
    const int height = view_.text_height(kDiffOpenLines);
    // Each pane asks for exactly the opening size while the window's child is measured, so its
    // natural size holds the bar, both titles, both panes side by side and the status line; then
    // the panes ask for nothing again, so the window can be made smaller than it opens.
    for (DiffPane* pane : {&view_.left(), &view_.right()}) {
        gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(pane->widget()), width);
        gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(pane->widget()), height);
    }
    const int natural_width = natural(gtk_window_get_child(window_), GTK_ORIENTATION_HORIZONTAL);
    const int natural_height = natural(gtk_window_get_child(window_), GTK_ORIENTATION_VERTICAL);
    for (DiffPane* pane : {&view_.left(), &view_.right()}) {
        gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(pane->widget()), -1);
        gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(pane->widget()), -1);
    }
    const WindowSize size =
        fit_window_size(WindowSize{natural_width, natural_height}, screens_of(window_));
    gtk_window_set_default_size(window_, size.width, size.height);
}

void DiffWindow::update_changes() {
    const gboolean enabled = view_.change_count() != 0 ? TRUE : FALSE;
    for (const char* name : {"previous-change", "next-change"}) {
        GAction* action = g_action_map_lookup_action(G_ACTION_MAP(window_), name);
        g_simple_action_set_enabled(G_SIMPLE_ACTION(action), enabled);
    }
    update_choices();
}

void DiffWindow::update_choices() {
    constexpr const char* kActions[] = {"use-left", "use-both", "keep-mine"};
    for (std::size_t i = 0; i < choice_buttons_.size(); ++i) {
        const auto choice = static_cast<DiffChoice>(i);
        GAction* action = g_action_map_lookup_action(G_ACTION_MAP(window_), kActions[i]);
        g_simple_action_set_enabled(G_SIMPLE_ACTION(action),
                                    view_.can_choose(choice) ? TRUE : FALSE);
        const bool shown =
            view_.choices_offered() && (choice != DiffChoice::KeepMine || view_.has_open_place());
        gtk_widget_set_visible(choice_buttons_[i], shown ? TRUE : FALSE);
    }
}

void DiffWindow::update_folds() {
    const gboolean enabled = view_.fold_count() != 0 ? TRUE : FALSE;
    GAction* action = g_action_map_lookup_action(G_ACTION_MAP(window_), "toggle-folds");
    g_simple_action_set_enabled(G_SIMPLE_ACTION(action), enabled);
    const bool shown = view_.folds_shown();
    gtk_button_set_label(GTK_BUTTON(fold_button_), shown ? "Fold Unchanged" : "Show All");
    gtk_widget_set_tooltip_text(fold_button_, shown ? "Fold the unchanged lines (F4)"
                                                    : "Show the unchanged lines (F4)");
}

} // namespace vermilion::ui
