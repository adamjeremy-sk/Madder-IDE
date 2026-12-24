// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Editor tab's two check boxes on a real display (the tests skip without one):
// auto-indent and bracket shading, their place and labels, what they show and store, and when
// they are a change.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "core/editor_settings.h"
#include "ui/settings_page_editor.h"

namespace {

using vermilion::EditorSettings;
using vermilion::ui::EditorSettingsPage;

bool g_display = false;

// Where `child` sits in `grid`: its column, its row and its width in cells.
std::vector<int> cell_of(GtkWidget* grid, GtkWidget* child) {
    int column = -1;
    int row = -1;
    int width = 0;
    int height = 0;
    gtk_grid_query_child(GTK_GRID(grid), child, &column, &row, &width, &height);
    return {column, row, width};
}

class EditingPageTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    // The page is made here, after the display check: GTK widgets need a display. A window holds
    // its widget so that nothing is left floating.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        page_ = std::make_unique<EditorSettingsPage>();
        gtk_window_set_child(window_, page_->widget());
        page_->set_changed([this] { ++changes_; });
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkCheckButton* indent() const { return GTK_CHECK_BUTTON(page_->auto_indent_check()); }
    GtkCheckButton* brackets() const { return GTK_CHECK_BUTTON(page_->brackets_check()); }
    static bool ticked(GtkCheckButton* box) { return gtk_check_button_get_active(box) != FALSE; }
    EditorSettings stored(EditorSettings base = EditorSettings{}) const {
        page_->store(base);
        return base;
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<EditorSettingsPage> page_;
    int changes_ = 0;
};

TEST_F(EditingPageTest, TheTabWidthRowComesFirstAndTheBoxesFollowAlone) {
    GtkWidget* grid = page_->widget();
    ASSERT_TRUE(GTK_IS_GRID(grid));
    ASSERT_EQ(page_->left_cells().size(), 3u); // and the spelling Language row (LB-34)
    GtkWidget* label = page_->left_cells()[0];
    ASSERT_TRUE(GTK_IS_LABEL(label));
    EXPECT_EQ(std::string(gtk_label_get_label(GTK_LABEL(label))), std::string("_Tab width:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(label)), page_->tab_width_dropdown());
    EXPECT_EQ(cell_of(grid, label), std::vector<int>({0, 0, 1}));
    EXPECT_EQ(cell_of(grid, page_->tab_width_dropdown()), std::vector<int>({1, 0, 1}));
    GtkWidget* with = page_->left_cells()[1];
    EXPECT_EQ(std::string(gtk_label_get_label(GTK_LABEL(with))), std::string("Indent _with:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(with)), page_->indent_with_dropdown());
    EXPECT_EQ(cell_of(grid, with), std::vector<int>({0, 1, 1}));
    EXPECT_EQ(cell_of(grid, page_->indent_with_dropdown()), std::vector<int>({1, 1, 1}));
    EXPECT_EQ(cell_of(grid, page_->auto_indent_check()), std::vector<int>({0, 2, 2}));
    EXPECT_EQ(cell_of(grid, page_->brackets_check()), std::vector<int>({0, 3, 2}));
    EXPECT_EQ(cell_of(grid, page_->typewriter_check()), std::vector<int>({0, 4, 2}));
    EXPECT_EQ(cell_of(grid, page_->typewriter_click_check()), std::vector<int>({0, 5, 2}));
    // Spell checking below them (LB-34); without a dictionary the Language row says so.
    EXPECT_EQ(cell_of(grid, page_->spelling_check()), std::vector<int>({0, 6, 2}));
    EXPECT_EQ(cell_of(grid, page_->left_cells()[2]), std::vector<int>({0, 7, 1}));
    EXPECT_EQ(cell_of(grid, page_->no_dictionary_label()), std::vector<int>({1, 7, 1}));
    EXPECT_EQ(cell_of(grid, page_->vermilion_words_check()), std::vector<int>({0, 8, 2}));
    EXPECT_EQ(cell_of(grid, page_->personal_words_check()), std::vector<int>({0, 9, 2}));
}

TEST_F(EditingPageTest, TheTabHasNoNotes) {
    int children = 0;
    for (GtkWidget* child = gtk_widget_get_first_child(page_->widget()); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        ++children;
    }
    EXPECT_EQ(children, 13); // eight of the editing settings, five of spell checking
}

TEST_F(EditingPageTest, TheBoxesHaveTheirLabelsAndAccessLetters) {
    EXPECT_EQ(std::string(gtk_check_button_get_label(indent())), std::string("Auto-_indent"));
    EXPECT_TRUE(gtk_check_button_get_use_underline(indent()));
    EXPECT_EQ(std::string(gtk_check_button_get_label(brackets())),
              std::string("_Matching brackets"));
    EXPECT_TRUE(gtk_check_button_get_use_underline(brackets()));
}

// The second box is about the first, so it can only be ticked with that one (Adam, 2026-12-23).
TEST_F(EditingPageTest, TypewriterModeHasABoxAndItsClickAnother) {
    GtkCheckButton* mode = GTK_CHECK_BUTTON(page_->typewriter_check());
    GtkCheckButton* click = GTK_CHECK_BUTTON(page_->typewriter_click_check());
    EXPECT_EQ(std::string(gtk_check_button_get_label(mode)), std::string("T_ypewriter mode"));
    EXPECT_EQ(std::string(gtk_check_button_get_label(click)), std::string("Centre on a clic_k"));
    page_->load(vermilion::default_settings());
    EXPECT_FALSE(ticked(mode));
    EXPECT_FALSE(ticked(click));
    EXPECT_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(click)));
    changes_ = 0;
    gtk_check_button_set_active(mode, TRUE);
    EXPECT_EQ(changes_, 1);
    EXPECT_TRUE(gtk_widget_get_sensitive(GTK_WIDGET(click)));
    EXPECT_TRUE(stored().typewriter_mode);
    EXPECT_FALSE(stored().typewriter_click);
    gtk_check_button_set_active(click, TRUE);
    EXPECT_EQ(changes_, 2);
    EXPECT_TRUE(stored().typewriter_click);
    EditorSettings settings;
    settings.typewriter_click = true;
    page_->load(settings);
    EXPECT_FALSE(ticked(mode));
    EXPECT_TRUE(ticked(click)); // kept while the first is off
    EXPECT_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(click)));
}

TEST_F(EditingPageTest, WhatToIndentWithIsStoredAndLoaded) {
    GtkDropDown* with = GTK_DROP_DOWN(page_->indent_with_dropdown());
    page_->load(vermilion::default_settings());
    EXPECT_EQ(gtk_drop_down_get_selected(with), 0u);
    changes_ = 0;
    gtk_drop_down_set_selected(with, 1);
    EXPECT_EQ(changes_, 1);
    const EditorSettings tabs = stored();
    EXPECT_EQ(tabs.indent_with, vermilion::IndentStyle::Tabs);
    page_->load(vermilion::default_settings());
    EXPECT_EQ(gtk_drop_down_get_selected(with), 0u);
    page_->load(tabs);
    EXPECT_EQ(gtk_drop_down_get_selected(with), 1u);
}

TEST_F(EditingPageTest, TheDefaultsTickAutoIndentOnly) {
    page_->load(vermilion::default_settings());
    EXPECT_TRUE(ticked(indent()));
    EXPECT_FALSE(ticked(brackets()));
}

TEST_F(EditingPageTest, LoadShowsBothSettings) {
    EditorSettings settings;
    settings.auto_indent = false;
    settings.highlight_matching_brackets = true;
    page_->load(settings);
    EXPECT_FALSE(ticked(indent()));
    EXPECT_TRUE(ticked(brackets()));
    page_->load(EditorSettings{});
    EXPECT_TRUE(ticked(indent()));
    EXPECT_FALSE(ticked(brackets()));
}

TEST_F(EditingPageTest, EachBoxIsStoredInItsOwnField) {
    page_->load(EditorSettings{});
    gtk_check_button_set_active(indent(), FALSE);
    EditorSettings back = stored();
    EXPECT_FALSE(back.auto_indent);
    EXPECT_FALSE(back.highlight_matching_brackets);
    gtk_check_button_set_active(indent(), TRUE);
    gtk_check_button_set_active(brackets(), TRUE);
    back = stored();
    EXPECT_TRUE(back.auto_indent);
    EXPECT_TRUE(back.highlight_matching_brackets);
}

TEST_F(EditingPageTest, StoreLeavesTheOtherFieldsAlone) {
    EditorSettings base;
    base.highlight_current_line = false;
    base.font = "Foo 9";
    base.tab_width = 8;
    base.confirm_large_reload = false;
    base.long_line_limit = 20000;
    page_->load(base);
    gtk_check_button_set_active(indent(), FALSE);
    gtk_check_button_set_active(brackets(), TRUE);
    EditorSettings back = stored(base);
    EXPECT_FALSE(back.auto_indent);
    EXPECT_TRUE(back.highlight_matching_brackets);
    back.auto_indent = base.auto_indent;
    back.highlight_matching_brackets = base.highlight_matching_brackets;
    EXPECT_TRUE(back == base);
}

TEST_F(EditingPageTest, LoadingIsNotAChange) {
    EditorSettings settings;
    settings.auto_indent = false;
    settings.highlight_matching_brackets = true;
    page_->load(settings);
    page_->load(EditorSettings{});
    EXPECT_EQ(changes_, 0);
}

TEST_F(EditingPageTest, TickingEitherBoxTellsTheWindow) {
    page_->load(EditorSettings{});
    gtk_check_button_set_active(indent(), FALSE);
    EXPECT_EQ(changes_, 1);
    gtk_check_button_set_active(brackets(), TRUE);
    EXPECT_EQ(changes_, 2);
}

} // namespace
