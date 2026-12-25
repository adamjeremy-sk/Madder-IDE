// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for what a page tells of an Undo and a Redo: once, however many edits they are.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <string>

#include "test_resource.h"
#include "ui/editor_page.h"

namespace {

using vermilion::ui::DocumentLoader;
using vermilion::ui::DocumentSaver;
using vermilion::ui::EditorPage;

struct Told {
    int edits = 0;
    int cursors = 0;
};

EditorPage::Callbacks counting(Told& told) {
    return EditorPage::Callbacks{[] {},
                                 [](int) {},
                                 [](bool) {},
                                 [&told] { ++told.cursors; },
                                 [](int) {},
                                 [](DocumentLoader::Outcome, const std::string&) {},
                                 [](int) {},
                                 [](DocumentSaver::Outcome, const std::string&) {},
                                 [&told] { ++told.edits; }};
}

TEST(PageHistoryTest, AnUndoAndARedoOfManyEditsAreToldOnce) {
    if (!gtk_init_check()) {
        GTEST_SKIP() << "no display";
    }
    gtk_source_init();
    test_resource::register_once();
    Told told;
    EditorPage page(counting(told));
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(page.buffer()); // borrowed
    gtk_text_buffer_set_enable_undo(buffer, TRUE);
    gtk_text_buffer_set_text(buffer, std::string(400, 'a').c_str(), -1);
    gtk_text_buffer_begin_user_action(buffer); // as a Replace All makes them
    for (int at = 0; at < 400; at += 2) {
        GtkTextIter begin;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_offset(buffer, &begin, at);
        gtk_text_buffer_get_iter_at_offset(buffer, &end, at + 1);
        gtk_text_buffer_delete(buffer, &begin, &end);
        gtk_text_buffer_insert(buffer, &begin, "b", -1);
    }
    gtk_text_buffer_end_user_action(buffer);
    const std::string replaced = page.text();
    told = Told{};
    gtk_text_buffer_undo(buffer);
    EXPECT_EQ(page.text(), std::string(400, 'a'));
    EXPECT_EQ(told.edits, 1);
    EXPECT_EQ(told.cursors, 1);
    told = Told{};
    gtk_text_buffer_redo(buffer);
    EXPECT_EQ(page.text(), replaced);
    EXPECT_EQ(told.edits, 1);
    EXPECT_LE(told.cursors, 1);
    // Afterwards every edit is told again.
    told = Told{};
    gtk_text_buffer_insert_at_cursor(buffer, "x", -1);
    gtk_text_buffer_insert_at_cursor(buffer, "y", -1);
    EXPECT_EQ(told.edits, 2);
}

} // namespace
