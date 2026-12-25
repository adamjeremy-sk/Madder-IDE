// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Settings pages' grid on a real display (the tests skip without one): the grid, the
// label, where the two kinds of row go, and the left cells that a page records.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "core/editor_settings.h"
#include "ui/settings_page.h"
#include "ui/settings_page_layout.h"

namespace {

using vermilion::EditorSettings;
using vermilion::ui::SettingsPage;

bool g_display = false;

// Where a child sits in its grid: column, row, width and height in cells.
struct Cell {
    int column = -1;
    int row = -1;
    int width = 0;
    int height = 0;
};

Cell cell_of(GtkWidget* grid, GtkWidget* child) {
    Cell cell;
    gtk_grid_query_child(GTK_GRID(grid), child, &cell.column, &cell.row, &cell.width, &cell.height);
    return cell;
}

// A page that lays out what the test asks for on its grid.
class GridPage : public SettingsPage {
public:
    GridPage() : grid_(vermilion::ui::settings_grid()) {} // floating; the window takes it over

    GtkWidget* widget() const override { return grid_; }
    void store(EditorSettings&) const override {}

    void row(GtkWidget* left, GtkWidget* control) { add_row(GTK_GRID(grid_), left, control); }
    void wide(GtkWidget* check) { vermilion::ui::settings_grid_wide_row(GTK_GRID(grid_), check); }

protected:
    void show_settings(const EditorSettings&) override {}

private:
    GtkWidget* grid_ = nullptr;
};

class SettingsLayoutTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    // The page is made here, after the display check: GTK widgets need a display. A window holds
    // its grid so that nothing is left floating.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        page_ = std::make_unique<GridPage>();
        gtk_window_set_child(window_, page_->widget());
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<GridPage> page_;
};

TEST_F(SettingsLayoutTest, TheGridHasTheMarginAndTheSpacing) {
    GtkWidget* grid = page_->widget();
    ASSERT_TRUE(GTK_IS_GRID(grid));
    EXPECT_EQ(gtk_widget_get_margin_top(grid), vermilion::ui::kSettingsMargin);
    EXPECT_EQ(gtk_widget_get_margin_bottom(grid), vermilion::ui::kSettingsMargin);
    EXPECT_EQ(gtk_widget_get_margin_start(grid), vermilion::ui::kSettingsMargin);
    EXPECT_EQ(gtk_widget_get_margin_end(grid), vermilion::ui::kSettingsMargin);
    EXPECT_EQ(gtk_grid_get_row_spacing(GTK_GRID(grid)), 10u);
    EXPECT_EQ(gtk_grid_get_column_spacing(GTK_GRID(grid)), 10u);
}

TEST_F(SettingsLayoutTest, TheLabelActivatesItsTarget) {
    GtkWidget* control = gtk_entry_new(); // floating
    GtkWidget* label = vermilion::ui::settings_label("_Tab width:", control);
    page_->row(label, control);
    EXPECT_EQ(std::string(gtk_label_get_label(GTK_LABEL(label))), std::string("_Tab width:"));
    EXPECT_TRUE(gtk_label_get_use_underline(GTK_LABEL(label)));
    EXPECT_EQ(gtk_label_get_mnemonic_widget(GTK_LABEL(label)), control);
    EXPECT_FLOAT_EQ(gtk_label_get_xalign(GTK_LABEL(label)), 0.0F);
}

TEST_F(SettingsLayoutTest, RowsGoUnderEachOtherWithTheWideOnes) {
    GtkWidget* first = gtk_label_new("First:");   // floating
    GtkWidget* first_control = gtk_entry_new();   // floating
    GtkWidget* wide = gtk_check_button_new();     // floating
    GtkWidget* second = gtk_check_button_new();   // floating
    GtkWidget* second_control = gtk_button_new(); // floating
    page_->row(first, first_control);
    page_->wide(wide);
    page_->row(second, second_control);
    GtkWidget* grid = page_->widget();
    const Cell a = cell_of(grid, first);
    const Cell b = cell_of(grid, first_control);
    const Cell c = cell_of(grid, wide);
    const Cell d = cell_of(grid, second);
    const Cell e = cell_of(grid, second_control);
    EXPECT_EQ(std::vector<int>({a.column, a.row, a.width, a.height}),
              std::vector<int>({0, 0, 1, 1}));
    EXPECT_EQ(std::vector<int>({b.column, b.row, b.width, b.height}),
              std::vector<int>({1, 0, 1, 1}));
    EXPECT_EQ(std::vector<int>({c.column, c.row, c.width, c.height}),
              std::vector<int>({0, 1, 2, 1}));
    EXPECT_EQ(std::vector<int>({d.column, d.row, d.width, d.height}),
              std::vector<int>({0, 2, 1, 1}));
    EXPECT_EQ(std::vector<int>({e.column, e.row, e.width, e.height}),
              std::vector<int>({1, 2, 1, 1}));
}

TEST_F(SettingsLayoutTest, ARowStartsBothCellsAtTheLeftAndCentresThem) {
    GtkWidget* left = gtk_label_new("Left:"); // floating
    GtkWidget* control = gtk_button_new();    // floating
    page_->row(left, control);
    for (GtkWidget* widget : {left, control}) {
        EXPECT_EQ(gtk_widget_get_halign(widget), GTK_ALIGN_START);
        EXPECT_EQ(gtk_widget_get_valign(widget), GTK_ALIGN_CENTER);
    }
}

TEST_F(SettingsLayoutTest, AWideRowStartsAtTheLeft) {
    GtkWidget* check = gtk_check_button_new(); // floating
    page_->wide(check);
    EXPECT_EQ(gtk_widget_get_halign(check), GTK_ALIGN_START);
}

TEST_F(SettingsLayoutTest, ThePageRecordsTheLeftCellsOfItsRowsOnly) {
    EXPECT_TRUE(page_->left_cells().empty());
    GtkWidget* first = gtk_label_new("First:"); // floating
    GtkWidget* wide = gtk_check_button_new();   // floating
    GtkWidget* second = gtk_check_button_new(); // floating
    page_->row(first, gtk_entry_new());
    page_->wide(wide);
    page_->row(second, gtk_button_new());
    EXPECT_EQ(page_->left_cells(), std::vector<GtkWidget*>({first, second}));
}

} // namespace
