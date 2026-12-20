// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the spelling adapter's pass on a real buffer and view (they skip without a display): the
// part in view first, the frontier through a long file, stale results never shown, typing pauses
// the pass, classes that change, and a long line cut at a blank.

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "spell_test_util.h"

namespace {

using spell_test::SpellDisplayTest;

using Words = std::vector<std::string>;

class SpellPassTest : public SpellDisplayTest {
protected:
    // Every set of marked words seen, one look per turn of the main loop, until the adapter is
    // settled (at most ten seconds).
    std::set<Words> states_until_settled() {
        std::set<Words> seen;
        diff_pixels::spin_until([this, &seen] {
            seen.insert(marked());
            return adapter_->settled();
        });
        seen.insert(marked());
        return seen;
    }

    // Scrolls the view so that line `line` is at its top, drawn there.
    void scroll_to(int line) {
        GtkTextIter at;
        gtk_text_buffer_get_iter_at_line(text(), &at, line);
        diff_pixels::spin_until([this, &at] {
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(view_), &at, 0.0, TRUE, 0.0, 0.0);
            diff_pixels::wait_drawn(view_);
            GdkRectangle visible;
            gtk_text_view_get_visible_rect(GTK_TEXT_VIEW(view_), &visible);
            GdkRectangle place;
            gtk_text_view_get_iter_location(GTK_TEXT_VIEW(view_), &at, &place);
            return place.y >= visible.y && place.y < visible.y + visible.height;
        });
    }

    // Whether the word at the start of line `line` is marked.
    bool line_marked(int line) const {
        GtkTextIter at;
        gtk_text_buffer_get_iter_at_line(text(), &at, line);
        return gtk_text_iter_has_tag(&at, adapter_->misspelt_tag());
    }
};

// `lines` lines of plain words, and the misspelt "wrold" at the start of line `wrong`.
std::string prose(int lines, int wrong) {
    std::string out;
    for (int line = 0; line < lines; ++line) {
        out += line == wrong ? "wrold" : "hello";
        out += " this line holds only words spelt right\n";
    }
    return out;
}

TEST_F(SpellPassTest, AStaleResultIsNeverShownEvenForAMoment) {
    show("Hello wrold here\n", nullptr);
    ASSERT_TRUE(diff_pixels::spin_until([this] { return adapter_->sending(); }));
    replace(6, 11, "world");
    const std::set<Words> seen = states_until_settled();
    EXPECT_EQ(seen, (std::set<Words>{Words{}}));
}

TEST_F(SpellPassTest, AResultOfOldRulesIsNeverShownEvenForAMoment) {
    show("// gtk_widget_show coment\n", "c");
    ASSERT_TRUE(diff_pixels::spin_until([this] { return adapter_->sending(); }));
    gtk_source_buffer_set_language(buffer_, nullptr);
    const std::set<Words> seen = states_until_settled();
    EXPECT_EQ(seen.count(Words{"coment"}), 0u);
    EXPECT_EQ(marked(), (Words{"gtk", "coment"}));
}

TEST_F(SpellPassTest, ThePartInViewIsCheckedFirst) {
    show(prose(6000, 5000), nullptr, 600, 300, false);
    scroll_to(5000);
    adapter_ = std::make_unique<vermilion::ui::SpellAdapter>(buffer_, view_, *checker_,
                                                             [] { return false; });
    ASSERT_TRUE(diff_pixels::spin_until([this] { return line_marked(5000); }));
    EXPECT_LE(adapter_->received(), 2u);
}

// The language is set once the view shows the end of the file, and the adapter made at once: so
// GtkSourceView has not worked through the file yet when the adapter's first step looks at it.
TEST_F(SpellPassTest, FarIntoALongFileTheFrontierIsWorkedForwardInPieces) {
    std::string code;
    while (code.size() < 3u * 1024 * 1024) {
        code += "static int f(int a) { return printf(\"%d hello\\n\", a); } // more words\n";
    }
    code += "// a wrold far down\n";
    show(code, nullptr, 600, 300, false);
    const int last = gtk_text_buffer_get_line_count(text()) - 2;
    scroll_to(last);
    gtk_source_buffer_set_language(buffer_, gtk_source_language_manager_get_language(
                                                gtk_source_language_manager_get_default(), "c"));
    adapter_ = std::make_unique<vermilion::ui::SpellAdapter>(buffer_, view_, *checker_,
                                                             [] { return false; });
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_line_offset(text(), &at, last, 5);
    // Up to a minute: the frontier goes through 3 MB, and a test run of twelve programs at a time
    // slows that down.
    const gint64 end = g_get_monotonic_time() + 60 * G_USEC_PER_SEC;
    while (!gtk_text_iter_has_tag(&at, adapter_->misspelt_tag()) && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
    ASSERT_TRUE(gtk_text_iter_has_tag(&at, adapter_->misspelt_tag()));
    EXPECT_LT(adapter_->longest_step_us(), 150 * 1000);
}

TEST_F(SpellPassTest, AnEditTakesTheFrontierBackToTheLineBeforeIt) {
    std::string code;
    for (int line = 0; line < 40; ++line) {
        code += "int a" + std::to_string(line) + "; // a coment\n";
    }
    show(code, "c");
    ASSERT_TRUE(settle());
    EXPECT_EQ(adapter_->frontier(), gtk_text_buffer_get_char_count(text()));
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_line(text(), &at, 20);
    gtk_text_buffer_insert(text(), &at, "x", -1);
    gtk_text_buffer_get_iter_at_line(text(), &at, 19);
    EXPECT_EQ(adapter_->frontier(), gtk_text_iter_get_offset(&at));
    ASSERT_TRUE(settle());
}

TEST_F(SpellPassTest, AChangeOfLanguageChecksEverythingAgain) {
    show("// gtk_widget_show CamelCase wrold\n", "c");
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
    gtk_source_buffer_set_language(buffer_, nullptr);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"gtk", "CamelCase", "wrold"}));
    gtk_source_buffer_set_language(buffer_, gtk_source_language_manager_get_language(
                                                gtk_source_language_manager_get_default(), "c"));
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
}

TEST_F(SpellPassTest, TypingHoldsThePassBack) {
    // The first key comes as soon as the first piece is back, so however fast the machine checks,
    // nearly all of the 20,000 lines (about 110 pieces) are left, the misspelt last line among
    // them: while keys come sooner after each other than the pause, no piece goes out.
    show(prose(20000, 19999), nullptr);
    ASSERT_TRUE(diff_pixels::spin_until([this] { return adapter_->received() > 0; }));
    const gint64 pause = static_cast<gint64>(vermilion::ui::SpellAdapter::kEditPauseMs) * 1000;
    GtkTextIter start;
    std::size_t before = 0;
    bool held = false;
    // A burst in which a machine too busy to turn the main loop let a key come only after the
    // pause lets the pass go on, as it should, and proves nothing: it is typed again.
    for (int burst = 0; burst < 5 && !held; ++burst) {
        gtk_text_buffer_get_start_iter(text(), &start);
        gtk_text_buffer_insert(text(), &start, "x", -1);
        diff_pixels::spin_until([this] { return !adapter_->sending(); });
        before = adapter_->received();
        gint64 last = 0;
        gint64 longest = 0;
        for (int key = 0; key < 10; ++key) {
            gtk_text_buffer_get_start_iter(text(), &start);
            gtk_text_buffer_insert(text(), &start, "x", -1);
            const gint64 now = g_get_monotonic_time();
            if (key > 0) {
                longest = std::max(longest, now - last);
            }
            last = now;
            diff_pixels::spin(50);
        }
        longest = std::max(longest, g_get_monotonic_time() - last);
        if (longest < pause) {
            held = true;
            EXPECT_EQ(adapter_->received(), before);
            EXPECT_FALSE(line_marked(19999));
        }
    }
    ASSERT_TRUE(held);
    ASSERT_TRUE(diff_pixels::spin_until([this, before] { return adapter_->received() > before; }));
}

TEST_F(SpellPassTest, LinesWhoseClassesChangeAreCheckedAgain) {
    show("int a;\nint wrold;\n", "c");
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{});
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(text(), &start);
    gtk_text_buffer_insert(text(), &start, "/* ", -1); // now all of it is a comment
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
}

TEST_F(SpellPassTest, ALongLineIsCutAtABlank) {
    std::string line;
    while (line.size() < 3u * vermilion::ui::SpellAdapter::kPieceChars) {
        line += "hello ";
    }
    show(line + "\n", nullptr);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{});
    EXPECT_GE(adapter_->received(), 3u);
}

} // namespace
