// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Settings window on a real display (the tests skip without one): how it gives its
// pages the main window's size. Two fake pages note what they are given.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/editor_settings.h"
#include "core/window_size.h"
#include "ui/settings_page.h"
#include "ui/settings_window.h"

namespace {

using vermilion::EditorSettings;
using vermilion::WindowSize;
using vermilion::ui::SettingsPage;
using vermilion::ui::SettingsWindow;
using Log = std::vector<std::string>;

bool g_display = false;

// A page that notes "load" when it is given the settings, and "size WxH" or "size none" when it is
// given the main window's size.
class SizePage : public SettingsPage {
public:
    explicit SizePage(Log* log) : log_(log) {
        box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0); // floating; the notebook takes it over
    }

    GtkWidget* widget() const override { return box_; }
    void store(EditorSettings&) const override {}

    void show_window_size(const std::optional<WindowSize>& size) override {
        log_->push_back(size ? "size " + std::to_string(size->width) + "x" +
                                   std::to_string(size->height)
                             : std::string("size none"));
    }

protected:
    void show_settings(const EditorSettings&) override { log_->push_back("load"); }

private:
    GtkWidget* box_ = nullptr;
    Log* log_;
};

class SettingsWindowSizeTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
    }

    void TearDown() override {
        window_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // The window with two pages; with_size: Host::window_size answers size_ (and counts the asks).
    void make(bool with_size) {
        SettingsWindow::Host host;
        host.current = [] { return vermilion::default_settings(); };
        if (with_size) {
            host.window_size = [this] {
                ++asks_;
                return size_;
            };
        }
        window_ = std::make_unique<SettingsWindow>(parent_, std::move(host));
        window_->add_page("One", std::make_unique<SizePage>(&first_));
        window_->add_page("Two", std::make_unique<SizePage>(&second_));
    }

    GtkWindow* parent_ = nullptr;
    std::unique_ptr<SettingsWindow> window_;
    std::optional<WindowSize> size_;
    int asks_ = 0;
    Log first_;
    Log second_;
};

TEST_F(SettingsWindowSizeTest, OpenGivesEveryPageTheMainWindowsSizeAfterTheSettings) {
    size_ = WindowSize{1234, 567};
    make(true);
    EXPECT_EQ(asks_, 0);
    window_->open();
    EXPECT_EQ(asks_, 1);
    EXPECT_EQ(first_, (Log{"load", "size 1234x567"}));
    EXPECT_EQ(second_, (Log{"load", "size 1234x567"}));
}

TEST_F(SettingsWindowSizeTest, AMaximizedMainWindowGivesNothing) {
    make(true);
    window_->open();
    EXPECT_EQ(asks_, 1);
    EXPECT_EQ(first_, (Log{"load", "size none"}));
    EXPECT_EQ(second_, (Log{"load", "size none"}));
}

TEST_F(SettingsWindowSizeTest, WithoutTheFunctionThePagesAreGivenNothing) {
    make(false);
    window_->open();
    EXPECT_EQ(first_, (Log{"load", "size none"}));
    EXPECT_EQ(second_, (Log{"load", "size none"}));
}

TEST_F(SettingsWindowSizeTest, EveryOpenAsksAgainButBringingItForwardDoesNot) {
    size_ = WindowSize{1000, 600};
    make(true);
    window_->open();
    window_->open();
    EXPECT_EQ(asks_, 1);
    EXPECT_EQ(first_, (Log{"load", "size 1000x600"}));
    size_ = WindowSize{1200, 800};
    window_->cancel();
    window_->open();
    EXPECT_EQ(asks_, 2);
    EXPECT_EQ(first_, (Log{"load", "size 1000x600", "load", "size 1200x800"}));
    EXPECT_EQ(second_, (Log{"load", "size 1000x600", "load", "size 1200x800"}));
}

} // namespace
