// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the status bar's two menu buttons: their labels are built anew only when they change.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <string>

#include "test_resource.h"
#include "ui/status_bar.h"

namespace {

using vermilion::ui::CursorStatus;
using vermilion::ui::StatusBar;

// The first label with this text below `widget`, or nullptr.
GtkWidget* label_with(GtkWidget* widget, const std::string& text) {
    if (GTK_IS_LABEL(widget) && text == gtk_label_get_text(GTK_LABEL(widget))) {
        return widget;
    }
    for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        if (GtkWidget* found = label_with(child, text)) {
            return found;
        }
    }
    return nullptr;
}

// The label that the menu button with this text shows (its menu has labels of its own), or nullptr.
GtkWidget* button_label(const StatusBar& bar, const std::string& text) {
    for (GtkWidget* child = gtk_widget_get_first_child(bar.widget()); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        if (GTK_IS_MENU_BUTTON(child) &&
            g_strcmp0(gtk_menu_button_get_label(GTK_MENU_BUTTON(child)), text.c_str()) == 0) {
            return label_with(gtk_widget_get_first_child(child), text);
        }
    }
    return nullptr;
}

CursorStatus status_of(const std::string& encoding, int line) {
    CursorStatus status;
    status.language = "C++";
    status.encoding = encoding;
    status.line_ending = "LF";
    status.line = line;
    status.column = 1;
    return status;
}

// The status bar is told of every move of the cursor, thousands of times in one Undo.
TEST(StatusBarTest, AMoveOfTheCursorLeavesTheMenuButtonsAlone) {
    if (!gtk_init_check()) {
        GTEST_SKIP() << "no display";
    }
    test_resource::register_once(); // the buttons' menus
    StatusBar bar;
    bar.show_document(status_of("UTF-8", 1));
    GtkWidget* encoding = button_label(bar, "UTF-8");
    GtkWidget* ending = button_label(bar, "LF");
    ASSERT_NE(encoding, nullptr);
    ASSERT_NE(ending, nullptr);
    bar.show_document(status_of("UTF-8", 2));
    EXPECT_NE(label_with(bar.widget(), "Ln 2, Col 1"), nullptr);
    EXPECT_EQ(button_label(bar, "UTF-8"), encoding);
    EXPECT_EQ(button_label(bar, "LF"), ending);
    bar.show_document(status_of("UTF-16 LE", 2));
    EXPECT_NE(button_label(bar, "UTF-16 LE"), nullptr);
    EXPECT_EQ(button_label(bar, "UTF-8"), nullptr);
}

} // namespace
