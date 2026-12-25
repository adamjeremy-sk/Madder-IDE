// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Files tab's start choice on a real display (the tests skip without one): the
// drop-down "On start", what it shows and stores, and when it is a change; and the page
// of a program that keeps no tabs, which has no start row and keeps the choice as it was.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>

#include "core/editor_settings.h"
#include "core/start_choice.h"
#include "ui/settings_page_files.h"

namespace {

using vermilion::EditorSettings;
using vermilion::StartChoice;
using vermilion::ui::FilesSettingsPage;

bool g_display = false;

// How many labels under `root` read `text`, mnemonic marks included.
int labels_reading(GtkWidget* root, const std::string& text) {
    int count = 0;
    if (GTK_IS_LABEL(root) && text == gtk_label_get_label(GTK_LABEL(root))) {
        ++count;
    }
    for (GtkWidget* child = gtk_widget_get_first_child(root); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        count += labels_reading(child, text);
    }
    return count;
}

class FilesPageStartTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    // The page is made here, after the display check: GTK widgets need a display. A window holds
    // its widget so that nothing is left floating.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        page_ = std::make_unique<FilesSettingsPage>(start_row());
        gtk_window_set_child(window_, page_->widget());
        page_->set_changed([this] { ++changes_; });
    }

    // Whether the page has the start row: the light editor's page does.
    virtual bool start_row() const { return true; }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkDropDown* dropdown() const { return GTK_DROP_DOWN(page_->start_dropdown()); }
    StartChoice stored() const {
        EditorSettings copy;
        page_->store(copy);
        return copy.start_choice;
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<FilesSettingsPage> page_;
    int changes_ = 0;
};

// The page of a program that keeps no tabs (core/editor_program.h): no start row.
class FilesPageWithoutStartTest : public FilesPageStartTest {
protected:
    bool start_row() const override { return false; }
};

TEST_F(FilesPageStartTest, TheDropDownIsOnThePageWithItsLabel) {
    EXPECT_EQ(labels_reading(page_->widget(), "On _start:"), 1);
    ASSERT_NE(page_->start_dropdown(), nullptr);
    EXPECT_TRUE(gtk_widget_is_ancestor(page_->start_dropdown(), page_->widget()));
    GList* labels = gtk_widget_list_mnemonic_labels(page_->start_dropdown()); // ours to free
    ASSERT_EQ(g_list_length(labels), 1u);
    EXPECT_EQ(std::string(gtk_label_get_label(GTK_LABEL(labels->data))), std::string("On _start:"));
    g_list_free(labels);
}

TEST_F(FilesPageStartTest, TheDropDownOffersTheTwoChoicesInOrder) {
    GListModel* model = gtk_drop_down_get_model(dropdown()); // borrowed
    ASSERT_TRUE(GTK_IS_STRING_LIST(model));
    ASSERT_EQ(g_list_model_get_n_items(model), 2u);
    EXPECT_EQ(std::string(gtk_string_list_get_string(GTK_STRING_LIST(model), 0)),
              std::string("Blank page"));
    EXPECT_EQ(std::string(gtk_string_list_get_string(GTK_STRING_LIST(model), 1)),
              std::string("Reopen last tabs"));
}

TEST_F(FilesPageStartTest, EachChoiceHasItsPlace) {
    EXPECT_EQ(FilesSettingsPage::start_choice_index(StartChoice::BlankPage), 0u);
    EXPECT_EQ(FilesSettingsPage::start_choice_index(StartChoice::ReopenTabs), 1u);
    EXPECT_EQ(FilesSettingsPage::start_choice_at(0), StartChoice::BlankPage);
    EXPECT_EQ(FilesSettingsPage::start_choice_at(1), StartChoice::ReopenTabs);
    EXPECT_EQ(FilesSettingsPage::start_choice_at(2), StartChoice::BlankPage);
    EXPECT_EQ(FilesSettingsPage::start_choice_at(GTK_INVALID_LIST_POSITION),
              StartChoice::BlankPage);
}

TEST_F(FilesPageStartTest, LoadShowsTheChoiceAndStoreGivesItBack) {
    EditorSettings settings;
    settings.start_choice = StartChoice::ReopenTabs;
    page_->load(settings);
    EXPECT_EQ(gtk_drop_down_get_selected(dropdown()), 1u);
    EXPECT_EQ(stored(), StartChoice::ReopenTabs);
    page_->load(vermilion::default_settings());
    EXPECT_EQ(gtk_drop_down_get_selected(dropdown()), 0u);
    EXPECT_EQ(stored(), StartChoice::BlankPage);
    EXPECT_EQ(changes_, 0);
}

TEST_F(FilesPageStartTest, ChoosingIsAChangeAndIsStored) {
    page_->load(EditorSettings{});
    gtk_drop_down_set_selected(dropdown(), 1);
    EXPECT_GE(changes_, 1);
    EXPECT_EQ(stored(), StartChoice::ReopenTabs);
}

TEST_F(FilesPageStartTest, StoreLeavesTheOtherFieldsAlone) {
    EditorSettings base;
    base.confirm_large_reload = false;
    base.long_line_limit = 20000;
    base.start_maximized = true;
    base.window_width = 900;
    page_->load(base);
    gtk_drop_down_set_selected(dropdown(), 1);
    EditorSettings back = base;
    page_->store(back);
    EXPECT_EQ(back.start_choice, StartChoice::ReopenTabs);
    back.start_choice = base.start_choice;
    EXPECT_TRUE(back == base);
}

TEST_F(FilesPageWithoutStartTest, ThePageHasNoStartRow) {
    EXPECT_EQ(page_->start_dropdown(), nullptr);
    EXPECT_EQ(labels_reading(page_->widget(), "On _start:"), 0);
    EXPECT_TRUE(gtk_widget_is_ancestor(page_->limit_spin(), page_->widget()));
    EXPECT_TRUE(gtk_widget_is_ancestor(page_->large_spin(), page_->widget()));
    EXPECT_TRUE(gtk_widget_is_ancestor(page_->confirm_check(), page_->widget()));
}

TEST_F(FilesPageWithoutStartTest, StoreKeepsEachStartChoiceAsItWas) {
    for (StartChoice choice : {StartChoice::ReopenTabs, StartChoice::BlankPage}) {
        EditorSettings settings;
        settings.start_choice = choice;
        page_->load(settings);
        EditorSettings back = settings;
        page_->store(back);
        EXPECT_TRUE(back == settings);
    }
    EXPECT_EQ(changes_, 0);
}

TEST_F(FilesPageWithoutStartTest, TheOtherRowsAreStillChangesAndStored) {
    EditorSettings base;
    base.start_choice = StartChoice::ReopenTabs;
    page_->load(base);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(page_->confirm_check()),
                                !base.confirm_large_reload);
    EXPECT_GE(changes_, 1);
    EditorSettings back = base;
    page_->store(back);
    EXPECT_EQ(back.confirm_large_reload, !base.confirm_large_reload);
    EXPECT_EQ(back.start_choice, StartChoice::ReopenTabs);
}

} // namespace
