// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the main window's start size on a real display (the tests skip without one): the
// screens of the display, the default size from Settings made to fit them, and Start maximized.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <vector>

#include "core/editor_settings.h"
#include "core/window_size.h"
#include "ui/start_size.h"

namespace {

using vermilion::EditorSettings;
using vermilion::WindowSize;
using vermilion::ui::apply_start_size;
using vermilion::ui::screen_sizes;
using Sizes = std::vector<WindowSize>;

bool g_display = false;

class StartSizeTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    // The window is made here, after the display check, and never shown.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
    }

    void TearDown() override {
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    static EditorSettings sized(int width, int height, bool maximized = false) {
        EditorSettings settings;
        settings.window_width = width;
        settings.window_height = height;
        settings.start_maximized = maximized;
        return settings;
    }

    WindowSize default_size() const {
        WindowSize size;
        gtk_window_get_default_size(window_, &size.width, &size.height);
        return size;
    }
    bool maximized() const { return gtk_window_is_maximized(window_) != FALSE; }

    GtkWindow* window_ = nullptr;
};

TEST_F(StartSizeTest, TheScreensAreTheMonitorsOfTheDisplayInOrder) {
    GdkDisplay* display = gdk_display_get_default(); // borrowed
    ASSERT_NE(display, nullptr);
    const Sizes sizes = screen_sizes(display);
    GListModel* monitors = gdk_display_get_monitors(display); // borrowed
    const guint count = g_list_model_get_n_items(monitors);
    ASSERT_GE(count, 1u);
    ASSERT_EQ(sizes.size(), static_cast<std::size_t>(count));
    for (guint i = 0; i < count; ++i) {
        GdkMonitor* monitor = GDK_MONITOR(g_list_model_get_item(monitors, i)); // ours to unref
        GdkRectangle geometry{};
        gdk_monitor_get_geometry(monitor, &geometry);
        g_object_unref(monitor);
        EXPECT_EQ(sizes[i].width, geometry.width);
        EXPECT_EQ(sizes[i].height, geometry.height);
        EXPECT_GT(sizes[i].width, 0);
        EXPECT_GT(sizes[i].height, 0);
    }
}

TEST_F(StartSizeTest, NoDisplayHasNoScreens) {
    EXPECT_TRUE(screen_sizes(nullptr).empty());
}

TEST_F(StartSizeTest, TheWindowGetsTheSizeOfSettings) {
    apply_start_size(window_, vermilion::default_settings(), Sizes{{1600, 1000}});
    EXPECT_EQ(default_size(), (WindowSize{1100, 700}));
    EXPECT_FALSE(maximized());
    apply_start_size(window_, sized(1300, 800), Sizes{{1600, 1000}});
    EXPECT_EQ(default_size(), (WindowSize{1300, 800}));
}

TEST_F(StartSizeTest, ASizeLargerThanTheLargestScreenIsShrunkToIt) {
    apply_start_size(window_, sized(7680, 4320), Sizes{{1280, 1024}, {1920, 1080}});
    EXPECT_EQ(default_size(), (WindowSize{1920, 1080}));
    apply_start_size(window_, sized(2000, 700), Sizes{{1600, 1000}});
    EXPECT_EQ(default_size(), (WindowSize{1600, 700}));
    EXPECT_FALSE(maximized());
}

TEST_F(StartSizeTest, WithoutScreensTheSizeOfSettingsIsKept) {
    apply_start_size(window_, sized(7680, 4320), Sizes{});
    EXPECT_EQ(default_size(), (WindowSize{7680, 4320}));
}

TEST_F(StartSizeTest, StartMaximizedAsksTheWindowToMaximizeAndKeepsTheSize) {
    apply_start_size(window_, sized(1300, 800, true), Sizes{{1600, 1000}});
    EXPECT_TRUE(maximized());
    EXPECT_EQ(default_size(), (WindowSize{1300, 800}));
}

} // namespace
