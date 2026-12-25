// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the preview window: its pages, its zoom, its ticks and its keys. On a real display.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>

#include "open_test_dir.h"
#include "print_test_util.h"
#include "ui/print_preview_window.h"
#include "ui/print_setup.h"

namespace {

using print_test::pump_until;
using vermilion::ui::PrintJob;
using vermilion::ui::PrintPreviewWindow;
using vermilion::ui::PrintSetup;
using vermilion::ui::PrintText;

class PrintPreviewWindowTest : public open_test::OpenTestDir {
protected:
    void SetUp() override {
        if (!print_test::display()) {
            GTEST_SKIP() << "no display";
        }
        OpenTestDir::SetUp();
        setup_ = std::make_unique<PrintSetup>(path_of("print.ini"));
        preview_ = std::make_unique<PrintPreviewWindow>(nullptr, *setup_, [this] { ++prints_; });
        destroyed_ = vermilion::gtkx::connect<void(GtkWidget*)>(
            preview_->window(), "destroy", [this](GtkWidget*) { preview_.reset(); });
    }

    void TearDown() override {
        if (preview_) {
            gtk_window_destroy(preview_->window());
        }
        setup_.reset();
        OpenTestDir::TearDown();
    }

    void show(const std::string& text) {
        const auto buffer = print_test::document(text);
        PrintJob::Document document;
        document.text = std::make_shared<PrintText>(buffer.get());
        document.look.name = "a.txt";
        const auto all = document.text->all();
        preview_->show(std::move(document), all);
        ASSERT_TRUE(pump_until([this] { return preview_->pages() > 0; }));
    }

    // Presses a key as the window's own shortcuts take it.
    void press(guint key, GdkModifierType modifiers = static_cast<GdkModifierType>(0)) {
        GListModel* controllers = gtk_widget_observe_controllers(GTK_WIDGET(preview_->window()));
        for (guint i = 0; i < g_list_model_get_n_items(controllers); ++i) {
            g_autoptr(GObject) controller = G_OBJECT(g_list_model_get_item(controllers, i));
            if (!GTK_IS_SHORTCUT_CONTROLLER(controller)) {
                continue;
            }
            for (guint k = 0; k < g_list_model_get_n_items(G_LIST_MODEL(controller)); ++k) {
                g_autoptr(GtkShortcut) shortcut =
                    GTK_SHORTCUT(g_list_model_get_item(G_LIST_MODEL(controller), k));
                GtkShortcutTrigger* trigger = gtk_shortcut_get_trigger(shortcut);
                if (GTK_IS_KEYVAL_TRIGGER(trigger) &&
                    gtk_keyval_trigger_get_keyval(GTK_KEYVAL_TRIGGER(trigger)) == key &&
                    gtk_keyval_trigger_get_modifiers(GTK_KEYVAL_TRIGGER(trigger)) == modifiers) {
                    gtk_shortcut_action_activate(gtk_shortcut_get_action(shortcut),
                                                 static_cast<GtkShortcutActionFlags>(0),
                                                 GTK_WIDGET(preview_->window()), nullptr);
                    g_object_unref(controllers);
                    return;
                }
            }
        }
        g_object_unref(controllers);
        ADD_FAILURE() << "no key " << gdk_keyval_name(key);
    }

    std::unique_ptr<PrintSetup> setup_;
    std::unique_ptr<PrintPreviewWindow> preview_;
    vermilion::gtkx::SignalConnection destroyed_;
    int prints_ = 0;
};

TEST_F(PrintPreviewWindowTest, TheKeysGoThroughThePages) {
    show(print_test::lines(400));
    const std::size_t last = preview_->pages() - 1;
    ASSERT_GT(last, 2U);
    EXPECT_EQ(preview_->page(), 0U);
    press(GDK_KEY_Page_Up);
    EXPECT_EQ(preview_->page(), 0U);
    press(GDK_KEY_Page_Down);
    EXPECT_EQ(preview_->page(), 1U);
    press(GDK_KEY_End, GDK_CONTROL_MASK);
    EXPECT_EQ(preview_->page(), last);
    press(GDK_KEY_Page_Down);
    EXPECT_EQ(preview_->page(), last);
    press(GDK_KEY_Home, GDK_CONTROL_MASK);
    EXPECT_EQ(preview_->page(), 0U);
}

TEST_F(PrintPreviewWindowTest, TheWholePageAtFirstAndTheZoomFromThere) {
    show("one\n");
    EXPECT_EQ(preview_->zoom(), 0);
    press(GDK_KEY_plus, GDK_CONTROL_MASK);
    const int larger = preview_->zoom();
    EXPECT_GE(larger, 50);
    press(GDK_KEY_minus, GDK_CONTROL_MASK);
    EXPECT_LT(preview_->zoom(), larger);
    press(GDK_KEY_0, GDK_CONTROL_MASK);
    EXPECT_EQ(preview_->zoom(), 0);
    for (int i = 0; i < 20; ++i) {
        press(GDK_KEY_plus, GDK_CONTROL_MASK);
    }
    EXPECT_EQ(preview_->zoom(), 300);
}

TEST_F(PrintPreviewWindowTest, AChangeOfTheOptionsIsShownAndThePageKept) {
    show(print_test::lines(400));
    preview_->go_to(2);
    vermilion::PrintOptions options = setup_->options();
    options.header = false;
    setup_->set_options(options);
    const std::size_t before = preview_->pages();
    preview_->refresh();
    ASSERT_TRUE(pump_until([this] { return preview_->pages() > 0; }));
    EXPECT_EQ(preview_->page(), 2U);
    EXPECT_LE(preview_->pages(), before);
}

TEST_F(PrintPreviewWindowTest, AShorterTextEndsOnItsLastPage) {
    show(print_test::lines(400));
    preview_->go_to(preview_->pages() - 1);
    show("one\n");
    EXPECT_EQ(preview_->pages(), 1U);
    EXPECT_EQ(preview_->page(), 0U);
}

TEST_F(PrintPreviewWindowTest, WithFewerPagesTheLastOneIsShown) {
    show(print_test::lines(3000));
    const std::size_t before = preview_->pages();
    preview_->go_to(before - 1);
    vermilion::PrintOptions options = setup_->options();
    options.header = false; // more room for lines
    setup_->set_options(options);
    preview_->refresh();
    ASSERT_TRUE(pump_until([this] { return preview_->pages() > 0; }));
    ASSERT_LT(preview_->pages(), before);
    EXPECT_EQ(preview_->page(), preview_->pages() - 1);
}

TEST_F(PrintPreviewWindowTest, CtrlPPrintsAndEscapeCloses) {
    show("one\n");
    press(GDK_KEY_p, GDK_CONTROL_MASK);
    EXPECT_EQ(prints_, 1);
    press(GDK_KEY_Escape);
    EXPECT_EQ(preview_, nullptr);
}

// The window goes while the text is still laid out: nothing is left to run.
TEST_F(PrintPreviewWindowTest, ClosedWhileItWorks) {
    const auto buffer = print_test::document(print_test::lines(60000));
    PrintJob::Document document;
    document.text = std::make_shared<PrintText>(buffer.get());
    const auto all = document.text->all();
    preview_->show(std::move(document), all);
    EXPECT_EQ(preview_->pages(), 0U);
    press(GDK_KEY_Page_Down);
    press(GDK_KEY_End, GDK_CONTROL_MASK);
    press(GDK_KEY_plus, GDK_CONTROL_MASK);
    press(GDK_KEY_p, GDK_CONTROL_MASK);
    EXPECT_EQ(prints_, 0);
    press(GDK_KEY_Escape);
    EXPECT_EQ(preview_, nullptr);
    pump_until([] { return false; }, 1);
}

} // namespace
