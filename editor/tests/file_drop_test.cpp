// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of FileDrop on a real display (they skip without one): which files of a drop are opened,
// what is said of the others, and what stays the text's (LB-63).

#include <gio/gio.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "ui/file_drop.h"

namespace {

using vermilion::ui::FileDrop;

class FileDropTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (!gtk_init_check()) {
            GTEST_SKIP() << "no display";
        }
        window_ = gtk_window_new(); // destroyed in TearDown
        drop_ = std::make_unique<FileDrop>(
            window_, FileDrop::Callbacks{[this](const std::vector<std::string>& paths) {
                                             opened_.push_back(paths);
                                         },
                                         [this](const std::string& message, const std::string&) {
                                             errors_.push_back(message);
                                         }});
    }

    void TearDown() override {
        drop_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(GTK_WINDOW(window_));
        }
    }

    // Drops these addresses as GTK does, once it has read them: whether they were taken.
    bool drop(const std::vector<std::string>& uris) {
        GSList* files = nullptr;
        for (const std::string& uri : uris) {
            files = g_slist_append(files, g_file_new_for_uri(uri.c_str()));
        }
        GValue value = G_VALUE_INIT;
        g_value_init(&value, GDK_TYPE_FILE_LIST);
        g_value_take_boxed(&value, gdk_file_list_new_from_list(files));
        g_slist_free_full(files, g_object_unref);
        gboolean taken = FALSE;
        g_signal_emit_by_name(drop_->target(), "drop", &value, 5.0, 5.0, &taken);
        g_value_unset(&value);
        return taken != FALSE;
    }

    GtkWidget* window_ = nullptr;
    std::unique_ptr<FileDrop> drop_;
    std::vector<std::vector<std::string>> opened_;
    std::vector<std::string> errors_;
};

TEST_F(FileDropTest, TheFilesAreOpenedTogetherInTheirOrder) {
    EXPECT_TRUE(drop({"file:///home/me/b.txt", "file:///home/me/a%20h%C3%B6he.txt"}));
    const std::vector<std::vector<std::string>> expected = {
        {"/home/me/b.txt", "/home/me/a h\xc3\xb6he.txt"}};
    EXPECT_EQ(opened_, expected);
    EXPECT_TRUE(errors_.empty());
}

TEST_F(FileDropTest, ALinkIsLeftToTheText) {
    EXPECT_FALSE(drop({"https://example.org/a.txt"}));
    EXPECT_FALSE(drop({"http://example.org/", "https://example.org/b"}));
    EXPECT_FALSE(drop({}));
    EXPECT_TRUE(opened_.empty());
    EXPECT_TRUE(errors_.empty());
}

TEST_F(FileDropTest, WhatIsNotOnThisComputerIsToldOnce) {
    EXPECT_TRUE(drop({"nowhere://phone/a.txt", "file:///home/me/b.txt", "nowhere://phone/c.txt"}));
    const std::vector<std::vector<std::string>> expected = {{"/home/me/b.txt"}};
    EXPECT_EQ(opened_, expected);
    ASSERT_EQ(errors_.size(), 1u);
    EXPECT_EQ(errors_[0], "Could not open \u201cnowhere://phone/a.txt\u201d and 1 more");
    EXPECT_TRUE(drop({"nowhere://phone/a.txt"}));
    EXPECT_EQ(opened_.size(), 1u);
    EXPECT_EQ(errors_.back(), "Could not open \u201cnowhere://phone/a.txt\u201d");
}

// It comes before the text view in the window, whose own target takes a drop as text; and it reads
// the files as soon as they come over the window, so that a link can still go to the text.
TEST_F(FileDropTest, ItIsAskedBeforeTheText) {
    auto* controller = GTK_EVENT_CONTROLLER(drop_->target());
    EXPECT_EQ(gtk_event_controller_get_widget(controller), window_);
    EXPECT_EQ(gtk_event_controller_get_propagation_phase(controller), GTK_PHASE_CAPTURE);
    EXPECT_TRUE(gtk_drop_target_get_preload(drop_->target()));
    EXPECT_EQ(gtk_drop_target_get_actions(drop_->target()), GDK_ACTION_COPY);
}

TEST_F(FileDropTest, NothingIsTakenOnceItIsGone) {
    GtkDropTarget* target = drop_->target();
    g_object_ref(target);
    drop_.reset();
    GValue value = G_VALUE_INIT;
    g_value_init(&value, GDK_TYPE_FILE_LIST);
    gboolean taken = FALSE;
    g_signal_emit_by_name(target, "drop", &value, 5.0, 5.0, &taken);
    EXPECT_FALSE(taken);
    g_value_unset(&value);
    g_object_unref(target);
}

} // namespace
