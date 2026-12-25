// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Appearance tab's start size on a real display (the tests skip without one): "Start
// maximized", the two number boxes and "Use current size".

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <optional>
#include <string>

#include "core/editor_settings.h"
#include "core/settings_keys.h"
#include "core/start_choice.h"
#include "core/window_size.h"
#include "ui/settings_page_appearance.h"

namespace {

using vermilion::EditorSettings;
using vermilion::WindowSize;
using vermilion::ui::AppearancePage;
namespace keys = vermilion::settings;

bool g_display = false;

class AppearancePageStartTest : public ::testing::Test {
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
        page_->set_changed([this] { ++changes_; });
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    GtkSpinButton* width() const { return GTK_SPIN_BUTTON(page_->width_spin()); }
    GtkSpinButton* height() const { return GTK_SPIN_BUTTON(page_->height_spin()); }
    bool maximized() const {
        return gtk_check_button_get_active(GTK_CHECK_BUTTON(page_->maximized_check())) != FALSE;
    }
    bool use_enabled() const { return gtk_widget_get_sensitive(page_->use_size_button()) != FALSE; }
    void use() { g_signal_emit_by_name(page_->use_size_button(), "clicked"); }

    // What the page stores into a copy of `base`.
    EditorSettings stored(const EditorSettings& base = EditorSettings{}) const {
        EditorSettings copy = base;
        page_->store(copy);
        return copy;
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<AppearancePage> page_;
    int changes_ = 0;
};

TEST_F(AppearancePageStartTest, TheNewControlsAreOnThePageWithTheirLabels) {
    for (GtkWidget* control : {page_->maximized_check(), page_->width_spin(), page_->height_spin(),
                               page_->use_size_button()}) {
        ASSERT_NE(control, nullptr);
        EXPECT_TRUE(gtk_widget_is_ancestor(control, page_->widget()));
    }
    EXPECT_EQ(std::string(gtk_check_button_get_label(GTK_CHECK_BUTTON(page_->maximized_check()))),
              std::string("Start ma_ximized"));
    EXPECT_TRUE(gtk_check_button_get_use_underline(GTK_CHECK_BUTTON(page_->maximized_check())));
    EXPECT_EQ(std::string(gtk_button_get_label(GTK_BUTTON(page_->use_size_button()))),
              std::string("Use c_urrent size"));
    EXPECT_TRUE(gtk_button_get_use_underline(GTK_BUTTON(page_->use_size_button())));
    // Since M2.8 "Start maximized" names the row: the width has no label of its own.
    GList* labels = gtk_widget_list_mnemonic_labels(page_->width_spin()); // ours to free
    EXPECT_EQ(g_list_length(labels), 0u);
    g_list_free(labels);
}

TEST_F(AppearancePageStartTest, TheNumberBoxesRunBetweenTheBounds) {
    GtkAdjustment* across = gtk_spin_button_get_adjustment(width());
    EXPECT_EQ(gtk_adjustment_get_lower(across), static_cast<double>(keys::kWindowWidthMin));
    EXPECT_EQ(gtk_adjustment_get_upper(across), static_cast<double>(keys::kWindowWidthMax));
    GtkAdjustment* down = gtk_spin_button_get_adjustment(height());
    EXPECT_EQ(gtk_adjustment_get_lower(down), static_cast<double>(keys::kWindowHeightMin));
    EXPECT_EQ(gtk_adjustment_get_upper(down), static_cast<double>(keys::kWindowHeightMax));
    EXPECT_EQ(gtk_spin_button_get_digits(width()), 0u);
    EXPECT_EQ(gtk_spin_button_get_digits(height()), 0u);
}

// The settings below hold no font, so the system font box is checked: the start settings are
// stored all the same.
TEST_F(AppearancePageStartTest, LoadShowsTheStartSettingsAndStoreGivesThemBack) {
    EditorSettings settings;
    settings.start_maximized = true;
    settings.window_width = 1500;
    settings.window_height = 900;
    page_->load(settings);
    EXPECT_TRUE(maximized());
    EXPECT_EQ(gtk_spin_button_get_value_as_int(width()), 1500);
    EXPECT_EQ(gtk_spin_button_get_value_as_int(height()), 900);
    const EditorSettings back = stored();
    EXPECT_TRUE(back.start_maximized);
    EXPECT_EQ(back.window_width, 1500);
    EXPECT_EQ(back.window_height, 900);
    page_->load(vermilion::default_settings());
    EXPECT_FALSE(maximized());
    EXPECT_EQ(gtk_spin_button_get_value_as_int(width()), keys::kWindowWidthDefault);
    EXPECT_EQ(gtk_spin_button_get_value_as_int(height()), keys::kWindowHeightDefault);
}

TEST_F(AppearancePageStartTest, ASizeOutsideTheBoundsIsMovedToTheNearestEnd) {
    page_->load(EditorSettings{});
    gtk_spin_button_set_value(width(), 100.0);
    gtk_spin_button_set_value(height(), 10.0);
    EXPECT_EQ(stored().window_width, keys::kWindowWidthMin);
    EXPECT_EQ(stored().window_height, keys::kWindowHeightMin);
    gtk_spin_button_set_value(width(), 99999.0);
    gtk_spin_button_set_value(height(), 99999.0);
    EXPECT_EQ(stored().window_width, keys::kWindowWidthMax);
    EXPECT_EQ(stored().window_height, keys::kWindowHeightMax);
}

TEST_F(AppearancePageStartTest, UseCurrentSizeIsDisabledWhileNoSizeIsGiven) {
    EXPECT_FALSE(use_enabled());
    page_->load(EditorSettings{});
    EXPECT_FALSE(use_enabled());
    page_->show_window_size(WindowSize{1234, 567});
    EXPECT_TRUE(use_enabled());
    page_->show_window_size(std::nullopt);
    EXPECT_FALSE(use_enabled());
    EXPECT_EQ(changes_, 0);
}

TEST_F(AppearancePageStartTest, UseCurrentSizePutsTheSizeIntoTheBoxes) {
    page_->load(vermilion::default_settings());
    page_->show_window_size(WindowSize{1234, 567});
    EXPECT_EQ(changes_, 0);
    use();
    EXPECT_EQ(gtk_spin_button_get_value_as_int(width()), 1234);
    EXPECT_EQ(gtk_spin_button_get_value_as_int(height()), 567);
    EXPECT_GE(changes_, 1);
    const EditorSettings back = stored();
    EXPECT_EQ(back.window_width, 1234);
    EXPECT_EQ(back.window_height, 567);
    EXPECT_FALSE(back.start_maximized);
}

TEST_F(AppearancePageStartTest, UseCurrentSizeKeepsASmallWindowWithinTheBounds) {
    page_->load(vermilion::default_settings());
    page_->show_window_size(WindowSize{500, 300});
    use();
    EXPECT_EQ(stored().window_width, keys::kWindowWidthMin);
    EXPECT_EQ(stored().window_height, keys::kWindowHeightMin);
}

TEST_F(AppearancePageStartTest, UseCurrentSizeWithoutASizeChangesNothing) {
    EditorSettings settings;
    settings.window_width = 900;
    settings.window_height = 600;
    page_->load(settings);
    use();
    page_->show_window_size(WindowSize{1234, 567});
    page_->show_window_size(std::nullopt);
    use();
    EXPECT_EQ(gtk_spin_button_get_value_as_int(width()), 900);
    EXPECT_EQ(gtk_spin_button_get_value_as_int(height()), 600);
    EXPECT_EQ(changes_, 0);
}

TEST_F(AppearancePageStartTest, LoadingIsNotAChangeButEveryNewControlIs) {
    EditorSettings settings;
    settings.start_maximized = true;
    settings.window_width = 1500;
    settings.window_height = 900;
    page_->load(settings);
    page_->load(EditorSettings{});
    EXPECT_EQ(changes_, 0);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(page_->maximized_check()), TRUE);
    const int after_box = changes_;
    EXPECT_GE(after_box, 1);
    gtk_spin_button_set_value(width(), 1300.0);
    const int after_width = changes_;
    EXPECT_GT(after_width, after_box);
    gtk_spin_button_set_value(height(), 800.0);
    EXPECT_GT(changes_, after_width);
}

TEST_F(AppearancePageStartTest, StoreLeavesTheOtherFieldsAlone) {
    EditorSettings base;
    base.tab_width = 8;
    base.confirm_large_reload = false;
    base.long_line_limit = 20000;
    base.start_choice = vermilion::StartChoice::ReopenTabs;
    page_->load(base);
    gtk_spin_button_set_value(width(), 1300.0);
    EditorSettings back = stored(base);
    EXPECT_EQ(back.window_width, 1300);
    back.window_width = base.window_width;
    EXPECT_TRUE(back == base);
}

} // namespace
