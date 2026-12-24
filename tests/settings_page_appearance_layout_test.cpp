// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Appearance tab's two columns on a real display (the tests skip without one): its
// rows and their first cells, the short labels of its check boxes, and the box beside "Start
// maximized".

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "ui/settings_page_appearance.h"

namespace {

using vermilion::ui::AppearancePage;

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

// The text of `widget` when it is a label; an empty string otherwise.
std::string label_text(GtkWidget* widget) {
    return GTK_IS_LABEL(widget) ? std::string(gtk_label_get_label(GTK_LABEL(widget)))
                                : std::string();
}

class AppearanceLayoutTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    // The page is made here, after the display check: GTK widgets need a display. A window holds
    // its widget so that nothing is left floating.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        page_ = std::make_unique<AppearancePage>();
        gtk_window_set_child(window_, page_->widget());
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<AppearancePage> page_;
};

TEST_F(AppearanceLayoutTest, TheThemeAndTheLanguageComeFirstAndTheBoxesFollow) {
    GtkWidget* grid = page_->widget();
    ASSERT_TRUE(GTK_IS_GRID(grid));
    const std::vector<GtkWidget*>& left = page_->left_cells();
    ASSERT_EQ(left.size(), 4u);
    ASSERT_TRUE(GTK_IS_LABEL(left[0]));
    EXPECT_EQ(label_text(left[0]), std::string("_Theme:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(left[0])), page_->colour_dropdown());
    ASSERT_TRUE(GTK_IS_LABEL(left[1]));
    EXPECT_EQ(label_text(left[1]), std::string("_Language:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(left[1])), page_->language_dropdown());
    EXPECT_EQ(left[2], page_->system_font_check());
    EXPECT_EQ(left[3], page_->maximized_check());
    EXPECT_EQ(cell_of(grid, left[0]), std::vector<int>({0, 0, 1}));
    EXPECT_EQ(cell_of(grid, page_->colour_dropdown()), std::vector<int>({1, 0, 1}));
    EXPECT_EQ(cell_of(grid, left[1]), std::vector<int>({0, 1, 1}));
    EXPECT_EQ(cell_of(grid, page_->language_dropdown()), std::vector<int>({1, 1, 1}));
    EXPECT_EQ(cell_of(grid, page_->highlight_check()), std::vector<int>({0, 2, 2}));
    EXPECT_EQ(cell_of(grid, page_->system_font_check()), std::vector<int>({0, 3, 1}));
    EXPECT_EQ(cell_of(grid, page_->font_button()), std::vector<int>({1, 3, 1}));
    EXPECT_EQ(cell_of(grid, page_->maximized_check()), std::vector<int>({0, 4, 1}));
    EXPECT_EQ(cell_of(grid, gtk_widget_get_parent(page_->width_spin())),
              std::vector<int>({1, 4, 1}));
}

TEST_F(AppearanceLayoutTest, TheBoxesHaveShortLabelsWithTheirAccessLetters) {
    struct Box {
        GtkWidget* widget;
        const char* label;
    };
    for (const Box& box : {Box{page_->highlight_check(), "_Highlight current line"},
                           Box{page_->system_font_check(), "Use _system font"},
                           Box{page_->maximized_check(), "Start ma_ximized"}}) {
        GtkCheckButton* check = GTK_CHECK_BUTTON(box.widget);
        EXPECT_EQ(std::string(gtk_check_button_get_label(check)), std::string(box.label));
        EXPECT_TRUE(gtk_check_button_get_use_underline(check));
    }
}

TEST_F(AppearanceLayoutTest, TheGridHoldsNineWidgetsAndNoOtherLabel) {
    int children = 0;
    std::vector<std::string> labels;
    for (GtkWidget* child = gtk_widget_get_first_child(page_->widget()); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        ++children;
        if (GTK_IS_LABEL(child)) {
            labels.push_back(label_text(child));
        }
    }
    EXPECT_EQ(children, 9);
    EXPECT_EQ(labels, (std::vector<std::string>{"_Theme:", "_Language:"}));
}

TEST_F(AppearanceLayoutTest, TheSizeBoxHoldsTheNumberBoxesAndTheButtonInOrder) {
    GtkWidget* box = gtk_widget_get_parent(page_->width_spin());
    ASSERT_TRUE(GTK_IS_BOX(box));
    EXPECT_EQ(gtk_orientable_get_orientation(GTK_ORIENTABLE(box)), GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* child = gtk_widget_get_first_child(box);
    EXPECT_EQ(child, page_->width_spin());
    child = gtk_widget_get_next_sibling(child);
    EXPECT_EQ(label_text(child), std::string("x"));
    child = gtk_widget_get_next_sibling(child);
    EXPECT_EQ(child, page_->height_spin());
    child = gtk_widget_get_next_sibling(child);
    EXPECT_EQ(label_text(child), std::string("pixels"));
    child = gtk_widget_get_next_sibling(child);
    EXPECT_EQ(child, page_->use_size_button());
    EXPECT_EQ(gtk_widget_get_next_sibling(child), nullptr);
}

} // namespace
