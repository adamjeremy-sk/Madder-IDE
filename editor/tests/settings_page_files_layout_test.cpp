// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Files tab's two columns on a real display (the tests skip without one): its rows,
// their first cells and short labels, and the box beside "Long line limit:".

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "ui/settings_page_files.h"

namespace {

using vermilion::ui::FilesSettingsPage;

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

class FilesLayoutTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    // The page is made here, after the display check: GTK widgets need a display. A window holds
    // its widget so that nothing is left floating.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        page_ = std::make_unique<FilesSettingsPage>();
        gtk_window_set_child(window_, page_->widget());
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<FilesSettingsPage> page_;
};

TEST_F(FilesLayoutTest, TheThreeLabelledRowsComeFirstAndTheBoxFollows) {
    GtkWidget* grid = page_->widget();
    ASSERT_TRUE(GTK_IS_GRID(grid));
    const std::vector<GtkWidget*>& left = page_->left_cells();
    ASSERT_EQ(left.size(), 3u);
    ASSERT_TRUE(GTK_IS_LABEL(left[0]));
    ASSERT_TRUE(GTK_IS_LABEL(left[1]));
    ASSERT_TRUE(GTK_IS_LABEL(left[2]));
    EXPECT_EQ(label_text(left[0]), std::string("On _start:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(left[0])), page_->start_dropdown());
    EXPECT_EQ(label_text(left[1]), std::string("Long _line limit:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(left[1])), page_->limit_spin());
    EXPECT_EQ(cell_of(grid, left[0]), std::vector<int>({0, 0, 1}));
    EXPECT_EQ(cell_of(grid, page_->start_dropdown()), std::vector<int>({1, 0, 1}));
    EXPECT_EQ(cell_of(grid, left[1]), std::vector<int>({0, 1, 1}));
    EXPECT_EQ(cell_of(grid, gtk_widget_get_parent(page_->limit_spin())),
              std::vector<int>({1, 1, 1}));
    EXPECT_EQ(label_text(left[2]), std::string("Large _file limit:"));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(left[2])), page_->large_spin());
    EXPECT_EQ(cell_of(grid, left[2]), std::vector<int>({0, 2, 1}));
    EXPECT_EQ(cell_of(grid, gtk_widget_get_parent(page_->large_spin())),
              std::vector<int>({1, 2, 1}));
    EXPECT_EQ(cell_of(grid, page_->confirm_check()), std::vector<int>({0, 3, 2}));
}

TEST_F(FilesLayoutTest, TheBoxHasAShortLabelWithItsAccessLetter) {
    GtkCheckButton* check = GTK_CHECK_BUTTON(page_->confirm_check());
    EXPECT_EQ(std::string(gtk_check_button_get_label(check)),
              std::string("Ask before _reloading files over 10 MB"));
    EXPECT_TRUE(gtk_check_button_get_use_underline(check));
}

TEST_F(FilesLayoutTest, TheGridHoldsSevenWidgets) {
    int children = 0;
    for (GtkWidget* child = gtk_widget_get_first_child(page_->widget()); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        ++children;
    }
    EXPECT_EQ(children, 7);
}

TEST_F(FilesLayoutTest, TheLimitBoxHoldsTheNumberBoxAndItsUnit) {
    GtkWidget* box = gtk_widget_get_parent(page_->limit_spin());
    ASSERT_TRUE(GTK_IS_BOX(box));
    EXPECT_EQ(gtk_orientable_get_orientation(GTK_ORIENTABLE(box)), GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* child = gtk_widget_get_first_child(box);
    EXPECT_EQ(child, page_->limit_spin());
    child = gtk_widget_get_next_sibling(child);
    EXPECT_EQ(label_text(child), std::string("characters"));
    EXPECT_EQ(gtk_widget_get_next_sibling(child), nullptr);
}

TEST_F(FilesLayoutTest, TheLargeFileBoxHoldsTheNumberBoxAndItsUnit) {
    GtkWidget* box = gtk_widget_get_parent(page_->large_spin());
    ASSERT_TRUE(GTK_IS_BOX(box));
    EXPECT_EQ(gtk_orientable_get_orientation(GTK_ORIENTABLE(box)), GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* child = gtk_widget_get_first_child(box);
    EXPECT_EQ(child, page_->large_spin());
    child = gtk_widget_get_next_sibling(child);
    EXPECT_EQ(label_text(child), std::string("MB"));
    EXPECT_EQ(gtk_widget_get_next_sibling(child), nullptr);
}

} // namespace
