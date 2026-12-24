// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the passage that Compare with Clipboard keeps: a selection that follows the edits made
// in it, and the whole text without one (LB-41). No display is needed.

#include "ui/text_passage.h"

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>

#include "ui/gtkx/object_ptr.h"

namespace {

using vermilion::ui::TextPassage;

class TextPassageTest : public ::testing::Test {
protected:
    TextPassageTest()
        : buffer_(vermilion::gtkx::ObjectPtr<GtkTextBuffer>::adopt(gtk_text_buffer_new(nullptr))) {
        gtk_text_buffer_set_text(buffer_.get(), "one\ntwo\nthree\n", -1);
    }

    void select(int from, int to) {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_offset(buffer_.get(), &start, from);
        gtk_text_buffer_get_iter_at_offset(buffer_.get(), &end, to);
        gtk_text_buffer_select_range(buffer_.get(), &start, &end);
    }

    void insert(int at, const char* text) {
        GtkTextIter place;
        gtk_text_buffer_get_iter_at_offset(buffer_.get(), &place, at);
        gtk_text_buffer_insert(buffer_.get(), &place, text, -1);
    }

    vermilion::gtkx::ObjectPtr<GtkTextBuffer> buffer_;
};

TEST_F(TextPassageTest, WithoutASelectionItIsTheWholeTextAsItIsNow) {
    TextPassage passage(buffer_.get());
    EXPECT_FALSE(passage.selection());
    insert(0, "zero\n");
    EXPECT_EQ(passage.text(), "zero\none\ntwo\nthree\n");
}

TEST_F(TextPassageTest, ASelectionStaysAfterItIsGoneAndTakesTheEdits) {
    select(4, 8);
    TextPassage passage(buffer_.get());
    EXPECT_TRUE(passage.selection());
    EXPECT_EQ(passage.text(), "two\n");
    select(0, 0);
    insert(5, "X");
    insert(0, "zero\n");
    EXPECT_EQ(passage.text(), "tXwo\n");
}

TEST_F(TextPassageTest, TextTypedAtEitherEndBelongsToIt) {
    select(4, 7);
    TextPassage passage(buffer_.get());
    insert(7, "!");
    insert(4, ">");
    EXPECT_EQ(passage.text(), ">two!");
}

// A reload from disk replaces the whole text: the passage is then all of it.
TEST_F(TextPassageTest, AReplacedTextIsThePassage) {
    select(4, 7);
    TextPassage passage(buffer_.get());
    gtk_text_buffer_set_text(buffer_.get(), "new\n", -1);
    EXPECT_EQ(passage.text(), "new\n");
}

TEST_F(TextPassageTest, ItKeepsTheBufferAndTakesItsMarksAway) {
    select(4, 7);
    auto passage = std::make_unique<TextPassage>(buffer_.get());
    GtkTextBuffer* raw = buffer_.get();
    g_object_ref(raw);
    buffer_.reset();
    EXPECT_EQ(passage->text(), "two");
    passage.reset();
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_offset(raw, &at, 4);
    GSList* marks = gtk_text_iter_get_marks(&at);
    int unnamed = 0;
    for (GSList* mark = marks; mark != nullptr; mark = mark->next) {
        unnamed += gtk_text_mark_get_name(GTK_TEXT_MARK(mark->data)) == nullptr ? 1 : 0;
    }
    g_slist_free(marks);
    EXPECT_EQ(unnamed, 0);
    g_object_unref(raw);
}

} // namespace
