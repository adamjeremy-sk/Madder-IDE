// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Settings window on a real display (the tests skip without one): the left cells of
// all its pages share one width, so that the second column starts at the same x on every tab.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <utility>
#include <vector>

#include "core/editor_settings.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/settings_page.h"
#include "ui/settings_page_layout.h"
#include "ui/settings_window.h"

namespace {

using vermilion::EditorSettings;
using vermilion::ui::SettingsPage;
using vermilion::ui::SettingsWindow;

bool g_display = false;

// A page with one row per text: a label with that text and an entry.
class RowsPage : public SettingsPage {
public:
    explicit RowsPage(const std::vector<const char*>& texts)
        : grid_(vermilion::ui::settings_grid()) { // floating; the window takes it over
        for (const char* text : texts) {
            GtkWidget* entry = gtk_entry_new(); // floating
            labels_.push_back(vermilion::ui::settings_label(text, entry));
            add_row(GTK_GRID(grid_), labels_.back(), entry);
        }
    }

    GtkWidget* widget() const override { return grid_; }
    void store(EditorSettings&) const override {}
    const std::vector<GtkWidget*>& labels() const { return labels_; }

protected:
    void show_settings(const EditorSettings&) override {}

private:
    GtkWidget* grid_ = nullptr;
    std::vector<GtkWidget*> labels_; // borrowed; the grid owns them
};

// The width that `widget` asks for.
int natural_width(GtkWidget* widget) {
    int minimum = 0;
    int natural = 0;
    gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural, nullptr,
                       nullptr);
    return natural;
}

// The height that `widget` asks for.
int natural_height(GtkWidget* widget) {
    int minimum = 0;
    int natural = 0;
    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, -1, &minimum, &natural, nullptr, nullptr);
    return natural;
}

class SettingsWindowColumnsTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        SettingsWindow::Host host;
        host.current = [] { return vermilion::default_settings(); };
        window_ = std::make_unique<SettingsWindow>(parent_, std::move(host));
    }

    void TearDown() override {
        window_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // Adds a page with one row per text; returns its labels (borrowed).
    std::vector<GtkWidget*> add(const std::vector<const char*>& texts) {
        auto page = std::make_unique<RowsPage>(texts);
        std::vector<GtkWidget*> labels = page->labels();
        window_->add_page("Rows", std::move(page));
        return labels;
    }

    GtkWindow* parent_ = nullptr;
    std::unique_ptr<SettingsWindow> window_;
};

TEST_F(SettingsWindowColumnsTest, TheLeftCellsOfAllPagesAreAsWideAsTheWidest) {
    // A label alone, in no group: the width that the longest text asks for.
    auto lone = vermilion::gtkx::ObjectPtr<GtkWidget>::adopt_floating(
        gtk_label_new("A much longer label than the others:"));
    const int widest = natural_width(lone.get());
    const std::vector<GtkWidget*> first = add({"Short:", "A much longer label than the others:"});
    const std::vector<GtkWidget*> second = add({"Mid length:"});
    const std::vector<GtkWidget*> third = add({});
    const std::vector<GtkWidget*> fourth = add({""});
    for (GtkWidget* label : {first[0], first[1], second[0], fourth[0]}) {
        EXPECT_EQ(natural_width(label), widest);
    }
    EXPECT_TRUE(third.empty());
}

TEST_F(SettingsWindowColumnsTest, OnlyTheWidthIsShared) {
    GtkWidget* one_line = add({"One line:"})[0];
    GtkWidget* two_lines = add({"Two\nlines:"})[0];
    EXPECT_GT(natural_height(two_lines), natural_height(one_line));
}

} // namespace
