// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the editor text view's dotted line on a real display (they skip without one): drawn
// under the misspelt words, dotted, in the colour given, a row for each display line of a word.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <string>
#include <vector>

#include "diff_pixels.h"
#include "spell_test_util.h"
#include "ui/editor_text_view.h"

namespace {

using spell_test::SpellDisplayTest;
using vermilion::ui::editor_text_view_set_underline;
using vermilion::ui::editor_text_view_set_underline_colour;
using vermilion::ui::editor_text_view_underline_colour;
using vermilion::ui::is_editor_text_view;
using vermilion::ui::kMisspeltDark;
using vermilion::ui::kMisspeltLight;

// How many rows of dots of `colour` the tree under `node` holds: repeat nodes whose child is one
// square of that colour.
int dot_rows(GskRenderNode* node, const GdkRGBA& colour) {
    switch (gsk_render_node_get_node_type(node)) {
    case GSK_REPEAT_NODE: {
        GskRenderNode* child = gsk_repeat_node_get_child(node);
        return gsk_render_node_get_node_type(child) == GSK_COLOR_NODE &&
                       gdk_rgba_equal(gsk_color_node_get_color(child), &colour)
                   ? 1
                   : 0;
    }
    case GSK_CONTAINER_NODE: {
        int found = 0;
        for (guint i = 0; i < gsk_container_node_get_n_children(node); ++i) {
            found += dot_rows(gsk_container_node_get_child(node, i), colour);
        }
        return found;
    }
    case GSK_CLIP_NODE:
        return dot_rows(gsk_clip_node_get_child(node), colour);
    case GSK_TRANSFORM_NODE:
        return dot_rows(gsk_transform_node_get_child(node), colour);
    case GSK_DEBUG_NODE:
        return dot_rows(gsk_debug_node_get_child(node), colour);
    case GSK_ROUNDED_CLIP_NODE:
        return dot_rows(gsk_rounded_clip_node_get_child(node), colour);
    case GSK_OPACITY_NODE:
        return dot_rows(gsk_opacity_node_get_child(node), colour);
    default:
        return 0;
    }
}

class SpellViewTest : public SpellDisplayTest {
protected:
    int rows_of(const char* colour) {
        diff_pixels::wait_drawn(view_);
        GskRenderNode* node = diff_pixels::drawing_of(view_);
        const int rows = node != nullptr ? dot_rows(node, diff_pixels::rgba(colour)) : 0;
        if (node != nullptr) {
            gsk_render_node_unref(node);
        }
        return rows;
    }

    // The colours of the bottom pixel line of the line of character `offset`, at its left edge and
    // kMisspeltDot pixels to the right (the gap after the first dot).
    std::vector<std::string> bottom_at(int offset) {
        diff_pixels::wait_drawn(view_);
        GtkTextIter at;
        gtk_text_buffer_get_iter_at_offset(text(), &at, offset);
        GdkRectangle place;
        gtk_text_view_get_iter_location(GTK_TEXT_VIEW(view_), &at, &place);
        int x = 0;
        int y = 0;
        gtk_text_view_buffer_to_window_coords(GTK_TEXT_VIEW(view_), GTK_TEXT_WINDOW_WIDGET, place.x,
                                              place.y + place.height - 1, &x, &y);
        const diff_pixels::Picture picture = diff_pixels::picture_of(view_);
        return {picture.at(x, y), picture.at(x + vermilion::ui::kMisspeltDot, y)};
    }
};

TEST_F(SpellViewTest, AMisspeltWordGetsARowOfRedDots) {
    show("Hello wrold\n", nullptr);
    EXPECT_TRUE(is_editor_text_view(view_));
    EXPECT_FALSE(is_editor_text_view(nullptr));
    ASSERT_TRUE(settle());
    EXPECT_EQ(rows_of(kMisspeltLight), 1);
    const std::vector<std::string> bottom = bottom_at(6);
    EXPECT_EQ(bottom[0], kMisspeltLight);
    EXPECT_NE(bottom[1], kMisspeltLight);
    // Nothing under the word that is spelt right.
    EXPECT_NE(bottom_at(0)[0], kMisspeltLight);
}

TEST_F(SpellViewTest, TheDotsAreDrawnAboveASelection) {
    show("Hello wrold\n", nullptr);
    ASSERT_TRUE(settle());
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_offset(text(), &start, 6);
    gtk_text_buffer_get_iter_at_offset(text(), &end, 11);
    gtk_text_buffer_select_range(text(), &start, &end);
    gtk_widget_grab_focus(view_);
    EXPECT_EQ(bottom_at(6)[0], kMisspeltLight);
}

TEST_F(SpellViewTest, TheColourIsTheOneGivenForTheScheme) {
    show("Hello wrold\n", nullptr);
    ASSERT_TRUE(settle());
    const GdkRGBA dark = diff_pixels::rgba(kMisspeltDark);
    editor_text_view_set_underline_colour(view_, dark);
    const GdkRGBA colour = editor_text_view_underline_colour(view_);
    EXPECT_TRUE(gdk_rgba_equal(&colour, &dark));
    EXPECT_EQ(rows_of(kMisspeltDark), 1);
    EXPECT_EQ(rows_of(kMisspeltLight), 0);
    EXPECT_EQ(bottom_at(6)[0], kMisspeltDark);
}

TEST_F(SpellViewTest, AWrappedWordGetsARowOnEachLine) {
    const std::string word(60, 'q');
    show("x " + word + "\n", nullptr, 200, 300);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view_), GTK_WRAP_CHAR);
    ASSERT_TRUE(settle());
    ASSERT_EQ(marked(), std::vector<std::string>{word});
    EXPECT_GE(rows_of(kMisspeltLight), 2);
}

TEST_F(SpellViewTest, WithoutATagOrWithCheckingOffNothingIsDotted) {
    show("Hello wrold\n", nullptr);
    ASSERT_TRUE(settle());
    adapter_->set_checking(false);
    EXPECT_EQ(rows_of(kMisspeltLight), 0);
    adapter_->set_checking(true);
    ASSERT_TRUE(settle());
    editor_text_view_set_underline(view_, nullptr);
    EXPECT_EQ(rows_of(kMisspeltLight), 0);
}

} // namespace
