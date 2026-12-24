// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of MenuFocus on a real display (they skip without one): the focus goes back to the text
// after a menu, to the fallback when the text is gone, and stays where a command put it (LB-18).

#include <gio/gio.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>

#include "ui/menu_focus.h"

namespace {

using vermilion::ui::MenuFocus;

bool g_display = false;

// Runs the main loop until `done` is true, 5 seconds at most.
template <typename Done>
bool spin_until(Done done) {
    const gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!done()) {
        if (g_get_monotonic_time() > end) {
            return false;
        }
        if (!g_main_context_iteration(nullptr, FALSE)) {
            g_usleep(1000);
        }
    }
    return true;
}

// A window with a menu bar of one menu, a menu button, and two text views.
class MenuFocusTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // destroyed in TearDown
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        g_autoptr(GMenu) entries = g_menu_new();
        g_menu_append(entries, "Entry", "test.entry");
        g_autoptr(GMenu) bar_model = g_menu_new();
        g_menu_append_submenu(bar_model, "Menu", G_MENU_MODEL(entries));
        bar_ = gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(bar_model));
        button_ = gtk_menu_button_new();
        gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(button_), G_MENU_MODEL(entries));
        text_ = gtk_text_view_new();
        other_ = gtk_text_view_new();
        g_autoptr(GSimpleActionGroup) group = g_simple_action_group_new();
        g_autoptr(GSimpleAction) entry = g_simple_action_new("entry", nullptr);
        g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(entry));
        gtk_widget_insert_action_group(GTK_WIDGET(window_), "test", G_ACTION_GROUP(group));
        for (GtkWidget* child : {bar_, button_, text_, other_}) {
            gtk_box_append(GTK_BOX(box), child);
        }
        gtk_window_set_child(window_, box);
        menus_ = std::make_unique<MenuFocus>(window_, [this] { return other_; });
        gtk_widget_grab_focus(text_);
        gtk_window_present(window_);
        ASSERT_TRUE(spin_until([this] { return gtk_widget_get_mapped(text_) != FALSE; }));
        ASSERT_EQ(focus(), text_);
    }

    void TearDown() override {
        menus_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkWidget* focus() const { return gtk_root_get_focus(GTK_ROOT(window_)); }

    // Opens the button's menu and waits until the focus is in it. The menu does not grab the
    // pointer and the keyboard as it usually does: of two tests that run at once on one display,
    // only one could have them, and the other's menu would close.
    void open_menu() {
        GtkWidget* menu = GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(button_)));
        gtk_popover_set_autohide(GTK_POPOVER(menu), FALSE);
        gtk_menu_button_popup(GTK_MENU_BUTTON(button_));
        gtk_widget_child_focus(menu, GTK_DIR_TAB_FORWARD);
        ASSERT_TRUE(spin_until(
            [&] { return focus() != nullptr && gtk_widget_is_ancestor(focus(), menu) != FALSE; }));
    }

    void close_menu() { gtk_menu_button_popdown(GTK_MENU_BUTTON(button_)); }

    GtkWindow* window_ = nullptr;
    GtkWidget* bar_ = nullptr; // borrowed, like the others: the window owns them
    GtkWidget* button_ = nullptr;
    GtkWidget* text_ = nullptr;
    GtkWidget* other_ = nullptr;
    std::unique_ptr<MenuFocus> menus_;
};

TEST_F(MenuFocusTest, AClosedMenuGivesTheFocusBackToTheText) {
    for (int round = 0; round < 2; ++round) {
        open_menu();
        close_menu();
        EXPECT_TRUE(spin_until([this] { return focus() == text_; })) << "round " << round;
    }
}

TEST_F(MenuFocusTest, WhileAMenuIsOpenTheFocusStaysInIt) {
    open_menu();
    GtkWidget* entry = focus();
    const gint64 end = g_get_monotonic_time() + 100 * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
    EXPECT_EQ(focus(), entry);
}

// A command that moves the focus itself (Next Tab) has the last word.
TEST_F(MenuFocusTest, AFocusSetByTheCommandIsLeftAlone) {
    open_menu();
    close_menu();
    gtk_widget_grab_focus(other_);
    bool idle = false;
    g_idle_add_once([](gpointer data) { *static_cast<bool*>(data) = true; }, &idle);
    ASSERT_TRUE(spin_until([&] { return idle; }));
    EXPECT_EQ(focus(), other_);
}

TEST_F(MenuFocusTest, ATextThatIsNoLongerShownGivesTheFallbackTheFocus) {
    open_menu();
    gtk_widget_set_visible(text_, FALSE);
    close_menu();
    EXPECT_TRUE(spin_until([this] { return focus() == other_; }));
}

// One menu closes and another opens before the main loop turns, as Left and Right along the menu
// bar do: the open one keeps the focus.
TEST_F(MenuFocusTest, AMenuOpenedRightAfterAnotherKeepsTheFocus) {
    GtkWidget* next = gtk_menu_button_new();
    g_autoptr(GMenu) entries = g_menu_new();
    g_menu_append(entries, "Entry", "test.entry");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(next), G_MENU_MODEL(entries));
    gtk_box_append(GTK_BOX(gtk_window_get_child(window_)), next);
    ASSERT_TRUE(spin_until([&] { return gtk_widget_get_mapped(next) != FALSE; }));
    open_menu();
    close_menu();
    button_ = next;
    open_menu();
    GtkWidget* menu = GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(next)));
    const gint64 end = g_get_monotonic_time() + 100 * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
    ASSERT_NE(focus(), nullptr);
    EXPECT_TRUE(gtk_widget_is_ancestor(focus(), menu));
}

// A click on the active tab gives the row of tabs the focus.
TEST_F(MenuFocusTest, TheRowOfTabsDoesNotGetTheFocusBack) {
    GtkWidget* tabs = gtk_notebook_new();
    gtk_notebook_append_page(GTK_NOTEBOOK(tabs), gtk_label_new("page"), gtk_label_new("tab"));
    gtk_box_append(GTK_BOX(gtk_window_get_child(window_)), tabs);
    ASSERT_TRUE(spin_until([&] { return gtk_widget_get_mapped(tabs) != FALSE; }));
    gtk_widget_grab_focus(tabs);
    ASSERT_EQ(focus(), tabs);
    open_menu();
    close_menu();
    EXPECT_TRUE(spin_until([this] { return focus() == other_; }));
}

TEST_F(MenuFocusTest, AMenuBarItemWithoutAnOpenMenuDoesNotKeepTheFocus) {
    GtkWidget* item = gtk_widget_get_first_child(bar_);
    ASSERT_NE(item, nullptr);
    gtk_widget_grab_focus(item);
    ASSERT_NE(focus(), text_);
    EXPECT_TRUE(spin_until([this] { return focus() == text_; }));
}

} // namespace
