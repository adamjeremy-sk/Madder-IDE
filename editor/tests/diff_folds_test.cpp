// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the fold tags of a diff pane's buffer on a real display (the tests skip without one):
// the three tags, the folds tagged in batches, one fold opened and closed, every fold shown and
// folded again, a marker over the look of syntax tags; and the fold of a marker row.

#include "ui/diff_folds.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_rows.h"
#include "diff_pixels.h"

namespace {

using diff_pixels::Picture;
using diff_pixels::picture_of;
using diff_pixels::rgba;
using diff_pixels::row_place;
using diff_pixels::spin_until;
using diff_pixels::wait_drawn;
using vermilion::DiffFold;
using vermilion::ui::add_fold_tags;
using vermilion::ui::close_fold;
using vermilion::ui::fold_of_marker;
using vermilion::ui::FoldTags;
using vermilion::ui::open_fold;
using vermilion::ui::set_marker_colours;
using vermilion::ui::show_all_folds;
using vermilion::ui::tag_folds;

bool g_display = false;

// 30 rows: three folds, the last one reaching the end of the text.
constexpr int kRows = 30;
const std::vector<DiffFold> kFolds = {{0, 1, 8}, {12, 13, 20}, {24, 25, 30}};

// The marker text colour and the marker row colour of the light scheme.
constexpr char kText[] = "#505050";
constexpr char kRow[] = "#CFCFCF";

class DiffFoldsTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        window_ = gtk_window_new();
        gtk_window_set_default_size(GTK_WINDOW(window_), 400, 600);
        view_ = GTK_TEXT_VIEW(gtk_text_view_new());
        gtk_text_view_set_monospace(view_, TRUE);
        gtk_window_set_child(GTK_WINDOW(window_), GTK_WIDGET(view_));
        buffer_ = gtk_text_view_get_buffer(view_);
        std::string text;
        for (int row = 0; row < kRows; ++row) {
            const bool marker = row == 0 || row == 12 || row == 24;
            text += marker ? std::string("42 unchanged lines") : "row " + std::to_string(row);
            if (row + 1 < kRows) {
                text += '\n';
            }
        }
        gtk_text_buffer_set_text(buffer_, text.c_str(), -1);
        gtk_window_present(GTK_WINDOW(window_));
        ASSERT_TRUE(wait_drawn(GTK_WIDGET(view_)));
    }

    void TearDown() override {
        if (window_ != nullptr) {
            gtk_window_destroy(GTK_WINDOW(window_));
        }
    }

    // The height of `row`, from the layout as it is now.
    int height(int row) const {
        int top = 0;
        int high = 0;
        row_place(view_, row, top, high);
        return high;
    }

    // Waits until exactly the rows of `hidden` (a list of row ranges, end not included) have no
    // height; true when they got there.
    bool hidden_rows_are(const std::vector<std::pair<int, int>>& hidden) const {
        return spin_until([&] {
            for (int row = 0; row < kRows; ++row) {
                bool in = false;
                for (const auto& range : hidden) {
                    in = in || (row >= range.first && row < range.second);
                }
                if ((height(row) == 0) != in) {
                    return false;
                }
            }
            return true;
        });
    }

    bool has_tag(GtkTextTag* tag, int row) const {
        GtkTextIter at;
        gtk_text_buffer_get_iter_at_line(buffer_, &at, row);
        return gtk_text_iter_has_tag(&at, tag) != FALSE;
    }

    GtkWidget* window_ = nullptr;
    GtkTextView* view_ = nullptr;
    GtkTextBuffer* buffer_ = nullptr;
};

gboolean bool_of(GtkTextTag* tag, const char* property) {
    gboolean value = FALSE;
    g_object_get(tag, property, &value, nullptr);
    return value;
}

std::string colour_of(GtkTextTag* tag, const char* property) {
    GdkRGBA* colour = nullptr;
    g_object_get(tag, property, &colour, nullptr);
    if (colour == nullptr) {
        return "(none)";
    }
    gchar* text = gdk_rgba_to_string(colour);
    std::string out(text);
    g_free(text);
    gdk_rgba_free(colour);
    return out;
}

TEST_F(DiffFoldsTest, TheThreeTagsAreMadeInOrderWithTheMarkerLook) {
    GtkTextTagTable* table = gtk_text_buffer_get_tag_table(buffer_);
    const int before = gtk_text_tag_table_get_size(table);
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    ASSERT_EQ(gtk_text_tag_table_get_size(table), before + 3);
    ASSERT_NE(tags.hidden, nullptr);
    ASSERT_NE(tags.marker, nullptr);
    ASSERT_NE(tags.opened, nullptr);
    EXPECT_LT(gtk_text_tag_get_priority(tags.hidden), gtk_text_tag_get_priority(tags.marker));
    EXPECT_LT(gtk_text_tag_get_priority(tags.marker), gtk_text_tag_get_priority(tags.opened));
    for (GtkTextTag* tag : {tags.hidden, tags.marker, tags.opened}) {
        gchar* name = nullptr;
        g_object_get(tag, "name", &name, nullptr);
        EXPECT_EQ(name, nullptr);
        g_free(name);
    }
    EXPECT_TRUE(bool_of(tags.hidden, "invisible-set"));
    EXPECT_TRUE(bool_of(tags.hidden, "invisible"));
    EXPECT_TRUE(bool_of(tags.opened, "invisible-set"));
    EXPECT_TRUE(bool_of(tags.opened, "invisible"));
    EXPECT_FALSE(bool_of(tags.marker, "invisible-set"));
    EXPECT_EQ(colour_of(tags.marker, "foreground-rgba"), "rgb(80,80,80)");
    EXPECT_EQ(colour_of(tags.marker, "background-rgba"), "rgb(207,207,207)");
    int weight = 0;
    PangoStyle style = PANGO_STYLE_ITALIC;
    PangoUnderline underline = PANGO_UNDERLINE_SINGLE;
    g_object_get(tags.marker, "weight", &weight, "style", &style, "underline", &underline, nullptr);
    EXPECT_TRUE(bool_of(tags.marker, "weight-set"));
    EXPECT_EQ(weight, PANGO_WEIGHT_NORMAL);
    EXPECT_TRUE(bool_of(tags.marker, "style-set"));
    EXPECT_EQ(style, PANGO_STYLE_NORMAL);
    EXPECT_TRUE(bool_of(tags.marker, "underline-set"));
    EXPECT_EQ(underline, PANGO_UNDERLINE_NONE);
    EXPECT_TRUE(bool_of(tags.marker, "strikethrough-set"));
    EXPECT_FALSE(bool_of(tags.marker, "strikethrough"));
    // Nothing is tagged yet.
    for (int row = 0; row < kRows; ++row) {
        EXPECT_FALSE(has_tag(tags.hidden, row) || has_tag(tags.marker, row) ||
                     has_tag(tags.opened, row))
            << row;
    }
}

TEST_F(DiffFoldsTest, SetMarkerColoursChangesTheTextAndTheColourBehindIt) {
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    set_marker_colours(tags, rgba("#B4B4B4"), rgba("#3C3C3C"));
    EXPECT_EQ(colour_of(tags.marker, "foreground-rgba"), "rgb(180,180,180)");
    EXPECT_EQ(colour_of(tags.marker, "background-rgba"), "rgb(60,60,60)");
}

TEST_F(DiffFoldsTest, TagFoldsTagsTheFoldsOfItsBatchOnly) {
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    tag_folds(buffer_, tags, kFolds, 1, 2);
    EXPECT_FALSE(has_tag(tags.marker, 0));
    EXPECT_TRUE(has_tag(tags.marker, 12));
    EXPECT_FALSE(has_tag(tags.marker, 24));
    EXPECT_FALSE(has_tag(tags.hidden, 1));
    EXPECT_FALSE(has_tag(tags.hidden, 12));
    EXPECT_TRUE(has_tag(tags.hidden, 13));
    EXPECT_TRUE(has_tag(tags.hidden, 19));
    EXPECT_FALSE(has_tag(tags.hidden, 20));
    EXPECT_FALSE(has_tag(tags.marker, 13));
    EXPECT_FALSE(has_tag(tags.hidden, 25));
    EXPECT_TRUE(hidden_rows_are({{13, 20}}));
    tag_folds(buffer_, tags, kFolds, 2, 3);
    EXPECT_TRUE(has_tag(tags.marker, 24));
    EXPECT_TRUE(has_tag(tags.hidden, 25));
    EXPECT_FALSE(has_tag(tags.marker, 0));
    tag_folds(buffer_, tags, kFolds, 0, 1);
    EXPECT_TRUE(has_tag(tags.marker, 0));
    EXPECT_FALSE(has_tag(tags.hidden, 0));
    EXPECT_TRUE(has_tag(tags.hidden, 1));
    EXPECT_TRUE(has_tag(tags.hidden, 7));
    EXPECT_FALSE(has_tag(tags.hidden, 8));
    // The last row keeps its height (see the next test).
    EXPECT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
    EXPECT_FALSE(has_tag(tags.opened, 0) || has_tag(tags.opened, 12) || has_tag(tags.opened, 24));
}

TEST_F(DiffFoldsTest, TheLastRowOfAFoldAtTheEndOfTheTextKeepsTheHeightOfARow) {
    // GTK lays out the last line of a text even when all of it is hidden, because the hidden tag
    // ends in that line (amendment A13): an empty row under the last marker.
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    tag_folds(buffer_, tags, kFolds, 0, kFolds.size());
    ASSERT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
    EXPECT_TRUE(has_tag(tags.hidden, kRows - 1));
    EXPECT_EQ(height(kRows - 1), height(24)); // the height of a row: the marker row's
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer_, &end);
    gtk_text_iter_backward_char(&end);
    EXPECT_TRUE(gtk_text_iter_has_tag(&end, tags.hidden)); // the last character is hidden too
}

TEST_F(DiffFoldsTest, OpeningAFoldShowsItsRowsAndHidesItsMarkerAndClosingFoldsItAgain) {
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    tag_folds(buffer_, tags, kFolds, 0, kFolds.size());
    ASSERT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
    open_fold(buffer_, tags, kFolds[1]);
    EXPECT_TRUE(has_tag(tags.opened, 12));
    EXPECT_FALSE(has_tag(tags.opened, 11) || has_tag(tags.opened, 13));
    EXPECT_FALSE(has_tag(tags.hidden, 13) || has_tag(tags.hidden, 19));
    EXPECT_TRUE(has_tag(tags.marker, 12)); // the marker keeps its tag; `opened` hides it
    EXPECT_TRUE(hidden_rows_are({{1, 8}, {12, 13}, {25, 29}}));
    close_fold(buffer_, tags, kFolds[1]);
    EXPECT_FALSE(has_tag(tags.opened, 12));
    EXPECT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
    open_fold(buffer_, tags, kFolds[0]);
    EXPECT_TRUE(hidden_rows_are({{0, 1}, {13, 20}, {25, 29}}));
}

TEST_F(DiffFoldsTest, ShowAllShowsEveryRowAndHidesEveryMarkerAndFoldingAgainRestoresThem) {
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    tag_folds(buffer_, tags, kFolds, 0, kFolds.size());
    open_fold(buffer_, tags, kFolds[1]);
    ASSERT_TRUE(hidden_rows_are({{1, 8}, {12, 13}, {25, 29}}));
    show_all_folds(tags, true);
    EXPECT_FALSE(bool_of(tags.hidden, "invisible-set"));
    EXPECT_TRUE(bool_of(tags.marker, "invisible-set"));
    EXPECT_TRUE(bool_of(tags.marker, "invisible"));
    EXPECT_TRUE(hidden_rows_are({{0, 1}, {12, 13}, {24, 25}}));
    // The ranges stay tagged: only two properties changed.
    EXPECT_TRUE(has_tag(tags.hidden, 1) && has_tag(tags.hidden, 25));
    EXPECT_FALSE(has_tag(tags.hidden, 13));
    show_all_folds(tags, false);
    EXPECT_TRUE(bool_of(tags.hidden, "invisible-set"));
    EXPECT_TRUE(bool_of(tags.hidden, "invisible"));
    EXPECT_FALSE(bool_of(tags.marker, "invisible-set"));
    // The fold opened alone is still open.
    EXPECT_TRUE(hidden_rows_are({{1, 8}, {12, 13}, {25, 29}}));
    close_fold(buffer_, tags, kFolds[1]);
    EXPECT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
}

TEST_F(DiffFoldsTest, AMarkerOpenedAfterShowAllAndFoldingAgainHasNoHeight) {
    // A tag whose `invisible` is set to false makes GTK lay out the line where it begins: the
    // marker row would keep its height once opened (amendment A13).
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    tag_folds(buffer_, tags, kFolds, 0, kFolds.size());
    show_all_folds(tags, true);
    ASSERT_TRUE(hidden_rows_are({{0, 1}, {12, 13}, {24, 25}}));
    show_all_folds(tags, false);
    ASSERT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
    open_fold(buffer_, tags, kFolds[1]);
    EXPECT_TRUE(hidden_rows_are({{1, 8}, {12, 13}, {25, 29}}));
    EXPECT_EQ(height(12), 0);
    show_all_folds(tags, true);
    show_all_folds(tags, false);
    open_fold(buffer_, tags, kFolds[0]);
    EXPECT_TRUE(hidden_rows_are({{0, 1}, {12, 13}, {25, 29}}));
}

TEST_F(DiffFoldsTest, AMarkerRowShowsItsOwnColoursOverTheLookOfSyntaxTags) {
    const FoldTags tags = add_fold_tags(buffer_, rgba(kText), rgba(kRow));
    tag_folds(buffer_, tags, kFolds, 0, kFolds.size());
    // A syntax tag below every other, as GtkSourceView makes them: red text on red, bold, italic,
    // underlined and struck through, over rows 9 to 12 (the marker row 12 included).
    GtkTextTag* syntax = gtk_text_buffer_create_tag(
        buffer_, nullptr, "foreground", "#FF0000", "background", "#FF0000", "weight",
        PANGO_WEIGHT_BOLD, "style", PANGO_STYLE_ITALIC, "underline", PANGO_UNDERLINE_SINGLE,
        "strikethrough", TRUE, nullptr);
    gtk_text_tag_set_priority(syntax, 0);
    GtkTextIter from;
    GtkTextIter to;
    gtk_text_buffer_get_iter_at_line(buffer_, &from, 9);
    gtk_text_buffer_get_iter_at_line(buffer_, &to, 13);
    gtk_text_buffer_apply_tag(buffer_, syntax, &from, &to);
    ASSERT_TRUE(hidden_rows_are({{1, 8}, {13, 20}, {25, 29}}));
    ASSERT_TRUE(wait_drawn(GTK_WIDGET(view_)));
    const Picture picture = picture_of(GTK_WIDGET(view_));
    const auto reds = [&](int row) {
        int top = 0;
        int high = 0;
        row_place(view_, row, top, high);
        int found = 0;
        for (int y = top; y < top + high; ++y) {
            for (int x = 0; x < picture.width; ++x) {
                found += picture.at(x, y) == "#FF0000" ? 1 : 0;
            }
        }
        return found;
    };
    EXPECT_GT(reds(9), 0);  // the syntax tag shows on a row of text
    EXPECT_EQ(reds(12), 0); // but not on the marker row
    // The middle of the space after "42": the colour behind the marker text, no glyph.
    GtkTextIter space;
    gtk_text_buffer_get_iter_at_line_offset(buffer_, &space, 12, 2);
    GdkRectangle cell;
    gtk_text_view_get_iter_location(view_, &space, &cell);
    int x = 0;
    int y = 0;
    gtk_text_view_buffer_to_window_coords(view_, GTK_TEXT_WINDOW_WIDGET, cell.x + cell.width / 2,
                                          cell.y + cell.height / 2, &x, &y);
    EXPECT_EQ(picture.at(x, y), kRow);
}

TEST(DiffFolds, FoldOfMarkerFindsTheFoldOfAMarkerRowOrNone) {
    EXPECT_EQ(fold_of_marker(kFolds, 0), 0U);
    EXPECT_EQ(fold_of_marker(kFolds, 12), 1U);
    EXPECT_EQ(fold_of_marker(kFolds, 24), 2U);
    for (const std::size_t row : {1U, 7U, 11U, 13U, 23U, 25U, 29U, 30U, 1000U}) {
        EXPECT_EQ(fold_of_marker(kFolds, row), kFolds.size()) << row;
    }
    EXPECT_EQ(fold_of_marker({}, 0), 0U);
}

} // namespace
