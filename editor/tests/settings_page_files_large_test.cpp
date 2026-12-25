// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Files tab's large-file limit on a real display (the tests skip without one): the
// number box "Large file limit", its range and steps, what it shows and stores, and its changes.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <memory>

#include "core/editor_settings.h"
#include "core/settings_keys.h"
#include "core/start_choice.h"
#include "ui/settings_page_files.h"

namespace {

using vermilion::EditorSettings;
using vermilion::StartChoice;
using vermilion::ui::FilesSettingsPage;

bool g_display = false;

class FilesPageLargeTest : public ::testing::Test {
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
        page_->set_changed([this] { ++changes_; });
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkSpinButton* spin() const { return GTK_SPIN_BUTTON(page_->large_spin()); }
    EditorSettings stored(const EditorSettings& base = EditorSettings{}) const {
        EditorSettings copy = base;
        page_->store(copy);
        return copy;
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<FilesSettingsPage> page_;
    int changes_ = 0;
};

TEST_F(FilesPageLargeTest, TheNumberBoxRunsFromTheLowestToTheHighestLimitInTens) {
    ASSERT_NE(page_->large_spin(), nullptr);
    EXPECT_TRUE(gtk_widget_is_ancestor(page_->large_spin(), page_->widget()));
    GtkAdjustment* adjustment = gtk_spin_button_get_adjustment(spin());
    EXPECT_EQ(gtk_adjustment_get_lower(adjustment),
              static_cast<double>(vermilion::settings::kLargeFileLimitMin));
    EXPECT_EQ(gtk_adjustment_get_upper(adjustment),
              static_cast<double>(vermilion::settings::kLargeFileLimitMax));
    EXPECT_EQ(gtk_adjustment_get_step_increment(adjustment), 10.0);
    EXPECT_EQ(gtk_adjustment_get_page_increment(adjustment), 100.0);
    EXPECT_EQ(gtk_spin_button_get_digits(spin()), 0u);
    EXPECT_TRUE(gtk_spin_button_get_numeric(spin()));
}

TEST_F(FilesPageLargeTest, LoadShowsTheLimit) {
    EditorSettings settings;
    settings.large_file_limit = 250;
    page_->load(settings);
    EXPECT_EQ(gtk_spin_button_get_value_as_int(spin()), 250);
    page_->load(EditorSettings{});
    EXPECT_EQ(gtk_spin_button_get_value_as_int(spin()), 100);
}

TEST_F(FilesPageLargeTest, StoreGivesBackWhatWasLoaded) {
    EditorSettings settings;
    settings.large_file_limit = 4000;
    page_->load(settings);
    EXPECT_EQ(stored().large_file_limit, std::uint64_t{4000});
}

TEST_F(FilesPageLargeTest, AChangeIsToldAndStored) {
    page_->load(EditorSettings{});
    const int before = changes_;
    gtk_spin_button_set_value(spin(), 500);
    EXPECT_GT(changes_, before);
    EXPECT_EQ(stored().large_file_limit, std::uint64_t{500});
}

TEST_F(FilesPageLargeTest, LoadingIsNotAChange) {
    EditorSettings settings;
    settings.large_file_limit = 250;
    page_->load(settings);
    page_->load(EditorSettings{});
    EXPECT_EQ(changes_, 0);
}

TEST_F(FilesPageLargeTest, AValueOutsideTheRangeIsMovedToTheNearestEnd) {
    page_->load(EditorSettings{});
    gtk_spin_button_set_value(spin(), 5);
    EXPECT_EQ(stored().large_file_limit, std::uint64_t{10});
    gtk_spin_button_set_value(spin(), 20000);
    EXPECT_EQ(stored().large_file_limit, std::uint64_t{10000});
}

TEST_F(FilesPageLargeTest, StoreLeavesTheOtherFieldsAlone) {
    EditorSettings base;
    base.long_line_limit = 40000;
    base.confirm_large_reload = false;
    base.start_choice = StartChoice::ReopenTabs;
    base.tab_width = 8;
    page_->load(base);
    gtk_spin_button_set_value(spin(), 30);
    EditorSettings back = stored(base);
    EXPECT_EQ(back.large_file_limit, std::uint64_t{30});
    back.large_file_limit = base.large_file_limit;
    EXPECT_TRUE(back == base);
}

TEST_F(FilesPageLargeTest, TheOtherControlsLeaveTheLimitAlone) {
    EditorSettings settings;
    settings.large_file_limit = 700;
    page_->load(settings);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(page_->limit_spin()), 40000);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(page_->confirm_check()), FALSE);
    EXPECT_EQ(stored().large_file_limit, std::uint64_t{700});
}

} // namespace
