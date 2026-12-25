// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Watches the window's focus go into a menu, and brings it back when the menu has closed.

#include "ui/menu_focus.h"

#include <gtk/gtk.h>

#include <functional>
#include <utility>

#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

namespace {

// The outermost popover that `widget` is in (a submenu is a popover inside its menu's), or null.
GtkWidget* outermost_popover(GtkWidget* widget) {
    GtkWidget* found = nullptr;
    for (GtkWidget* at = widget; at != nullptr; at = gtk_widget_get_parent(at)) {
        if (GTK_IS_POPOVER(at)) {
            found = at;
        }
    }
    return found;
}

// The menu that the focused `widget` belongs to: the outermost popover it is in, or, on an item of
// the menu bar or a menu button, the popover that hangs from it (a menu opened with the mouse
// leaves the focus on its item until the pointer is over an entry). Null when there is none.
GtkWidget* menu_of(GtkWidget* widget) {
    GtkWidget* outermost = outermost_popover(widget);
    if (outermost != nullptr) {
        return outermost;
    }
    for (GtkWidget* at = widget; at != nullptr && !GTK_IS_POPOVER_MENU_BAR(at);
         at = gtk_widget_get_parent(at)) {
        for (GtkWidget* child = gtk_widget_get_first_child(at); child != nullptr;
             child = gtk_widget_get_next_sibling(child)) {
            if (GTK_IS_POPOVER(child)) {
                return child;
            }
        }
        if (GTK_IS_MENU_BUTTON(at)) {
            return nullptr;
        }
    }
    return nullptr;
}

// Whether `widget` belongs to a menu, open or closed: the menu bar, a menu button or a popover.
bool in_menu(GtkWidget* widget) {
    return gtk_widget_get_ancestor(widget, GTK_TYPE_POPOVER) != nullptr ||
           gtk_widget_get_ancestor(widget, GTK_TYPE_POPOVER_MENU_BAR) != nullptr ||
           gtk_widget_get_ancestor(widget, GTK_TYPE_MENU_BUTTON) != nullptr;
}

} // namespace

MenuFocus::MenuFocus(GtkWindow* window, std::function<GtkWidget*()> fallback)
    : window_(window), fallback_(std::move(fallback)) {
    g_weak_ref_init(&before_, nullptr);
    g_weak_ref_init(&menu_, nullptr);
    focus_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        window_, "notify::focus-widget", [this](GObject*, GParamSpec*) { on_focus(); });
}

MenuFocus::~MenuFocus() {
    focus_.disconnect();
    closed_.disconnect();
    g_weak_ref_clear(&before_);
    g_weak_ref_clear(&menu_);
}

void MenuFocus::on_focus() {
    GtkWidget* focus = gtk_root_get_focus(GTK_ROOT(window_)); // borrowed
    if (focus == nullptr) {
        return;
    }
    if (!in_menu(focus)) {
        // A click on the active tab gives the notebook the focus: the keyboard goes back to the
        // text then, not to the row of tabs.
        g_weak_ref_set(&before_, GTK_IS_NOTEBOOK(focus) ? nullptr : focus);
        return;
    }
    GtkWidget* menu = menu_of(focus);
    // The click that closes a menu leaves the focus on its item of the menu bar, after "closed".
    // Tab and Ctrl+Tab never go to the menu bar, so with no menu open the focus is not meant there.
    if (gtk_widget_get_ancestor(focus, GTK_TYPE_POPOVER_MENU_BAR) != nullptr &&
        (menu == nullptr || gtk_widget_get_mapped(menu) == FALSE)) {
        later_.start(0, [this] { give_back(); });
    }
    auto watched = gtkx::ObjectPtr<GtkWidget>::adopt(GTK_WIDGET(g_weak_ref_get(&menu_)));
    if (menu == nullptr || menu == watched.get()) {
        return;
    }
    // One menu after another (Left and Right along the menu bar): only the last one counts.
    g_weak_ref_set(&menu_, menu);
    closed_ = gtkx::connect<void(GtkPopover*)>(
        menu, "closed", [this](GtkPopover*) { later_.start(0, [this] { give_back(); }); });
}

void MenuFocus::give_back() {
    GtkWidget* focus = gtk_root_get_focus(GTK_ROOT(window_)); // borrowed
    if (focus != nullptr) {
        GtkWidget* menu = menu_of(focus);
        if (!in_menu(focus) || (menu != nullptr && gtk_widget_get_mapped(menu) != FALSE)) {
            return;
        }
    }
    auto before = gtkx::ObjectPtr<GtkWidget>::adopt(GTK_WIDGET(g_weak_ref_get(&before_)));
    GtkWidget* target = before.get();
    if (target == nullptr || gtk_widget_get_mapped(target) == FALSE) {
        target = fallback_();
    }
    if (target != nullptr) {
        gtk_widget_grab_focus(target);
    }
}

} // namespace vermilion::ui
