// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the Merge of the banner "changed on disk": what goes into the text, and when it is not
// offered or refused. On a real display.

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#include "merge_test_util.h"
#include "ui/editor_page.h"

using namespace merge_test; // NOLINT: the names of the fixture

namespace {

TEST_F(MergeTest, ChangesInDifferentLinesAreBothInTheText) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n9\n10\n");
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\n9\n10\n");
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 3, 0));
    EXPECT_FALSE(page()->banner_visible());
    EXPECT_EQ(diffs_, 0);
    EXPECT_TRUE(modified());
    EXPECT_EQ(read_file(path_), "1\n2\n3\n4\nfive\n6\n7\n9\n10\n"); // nothing is written
    // The next save asks nothing: the text holds what the file had.
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), "1\nmine\n3\n4\nfive\n6\n7\n9\n10\n");
    EXPECT_FALSE(modified());
}

TEST_F(MergeTest, WhereBothChangedALineMineStaysAndTheDiffWindowShowsIt) {
    type_over(1, "mine");
    others_write("1\ntheirs\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\n8\n9\n");
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 1, 1));
    EXPECT_EQ(diffs_, 1);
    EXPECT_EQ(page()->banner_text(), vermilion::undecided_text("a.txt", 1, false));
}

TEST_F(MergeTest, WhatIsTypedWhileTheFileIsReadIsInIt) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    messages_.clear();
    g_signal_emit_by_name(merge_button(), "clicked");
    type_over(7, "typed meanwhile");
    ASSERT_TRUE(pump_until([this] { return !messages_.empty() && !external_->busy(); }));
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\ntyped meanwhile\n9\n");
}

TEST_F(MergeTest, TheTextOfTheLastSaveIsWhereItStarts) {
    type_over(1, "saved");
    ASSERT_TRUE(save_and_wait());
    type_over(3, "mine");
    others_write("1\nsaved\n3\n4\n5\n6\n7\neight\n9\n");
    merge();
    EXPECT_EQ(text(), "1\nsaved\n3\nmine\n5\n6\n7\neight\n9\n");
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 1, 0));
}

TEST_F(MergeTest, TheCursorStaysWithItsWords) {
    type_over(6, "mine");
    GtkTextIter place;
    gtk_text_buffer_get_iter_at_line_offset(buffer(), &place, 6, 2);
    gtk_text_buffer_place_cursor(buffer(), &place);
    others_write("0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n");
    merge();
    EXPECT_EQ(text(), "0\n1\n2\n3\n4\n5\n6\nmine\n8\n9\n");
    gtk_text_buffer_get_iter_at_mark(buffer(), &place, gtk_text_buffer_get_insert(buffer()));
    EXPECT_EQ(gtk_text_iter_get_line(&place), 7);
    EXPECT_EQ(gtk_text_iter_get_line_offset(&place), 2);
}

// The button had the keyboard, and goes with the bar.
TEST_F(MergeTest, TheKeyboardGoesBackToTheText) {
    gtk_window_set_child(parent_, tabs_->widget());
    gtk_window_present(parent_);
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    ASSERT_TRUE(pump_until([this] { return gtk_widget_get_mapped(merge_button()) != FALSE; }));
    gtk_widget_grab_focus(merge_button());
    merge();
    EXPECT_EQ(gtk_window_get_focus(parent_), page()->view());
    gtk_window_set_child(parent_, nullptr);
}

TEST_F(MergeTest, WindowsLineEndsAndAccentsAreMerged) {
    gtk_text_buffer_set_text(buffer(), "\u00e9t\u00e9\r\ndeux\r\ntrois\r\nquatre\r\n", -1);
    vermilion::TextFormat format = list_.find(id_)->format;
    format.line_ending = vermilion::LineEnding::CrLf;
    list_.set_format(id_, format, false);
    ASSERT_TRUE(save_and_wait());
    ASSERT_EQ(read_file(path_), "\u00e9t\u00e9\r\ndeux\r\ntrois\r\nquatre\r\n");
    type_over(0, "l'\u00e9t\u00e9");
    others_write("\u00e9t\u00e9\r\ndeux\r\ntrois\r\nquatre \u00e0 la fois\r\ncinq\r\n");
    merge();
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_),
              "l'\u00e9t\u00e9\r\ndeux\r\ntrois\r\nquatre \u00e0 la fois\r\ncinq\r\n");
}

// The changes refused by Keep mine would come back with the next merge, so there is none.
TEST_F(MergeTest, NotOfferedAfterKeepMine) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    g_signal_emit_by_name(button_in(page()->widget(), "Keep mine"), "clicked");
    ASSERT_TRUE(pump_until([this] { return !page()->banner_visible(); }));
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    EXPECT_EQ(merge_button(), nullptr);
    // A save starts it anew.
    saves_->save(id_);
    press("Save Anyway");
    ASSERT_TRUE(pump_until([this] { return !modified(); }));
    type_over(2, "mine too");
    others_write("1\nmine\n3\n4\n5\n6\n7\n8\nnine\n");
    EXPECT_NE(merge_button(), nullptr);
}

// A text without edits of the person's is reloaded, and where that is not done by itself, as for a
// line too long to show without a question, Reload is the button for it.
TEST_F(MergeTest, NotOfferedForADocumentWithoutEdits) {
    external_->set_long_line_limit(100);
    others_write("1\n" + std::string(200, 'x') + "\n3\n");
    EXPECT_FALSE(modified());
    EXPECT_EQ(merge_button(), nullptr);
}

TEST_F(MergeTest, NotOfferedForARecoveredDocument) {
    page()->restore_text("1\nmine\n3\n");
    page()->expect_file_time(path_, 1);
    others_write("1\n2\n3\n4\n");
    EXPECT_EQ(merge_button(), nullptr);
}

TEST_F(MergeTest, RefusedWhenTheFilesEncodingChanged) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nf\xFCnf\n6\n"); // Windows-1252 now
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_NE(messages_.back().find("Could not merge"), std::string::npos);
    EXPECT_TRUE(page()->banner_visible());
    type_over(2, "still editable");
    EXPECT_TRUE(modified());
}

TEST_F(MergeTest, RefusedWhenTheFileIsGoneOrABinaryOne) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n");
    fs::remove(path_);
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_NE(messages_.back().find("Could not merge"), std::string::npos);
    write_file(path_, std::string("1\n2\n\0\n4\n", 8));
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_NE(messages_.back().find("Could not merge"), std::string::npos);
    EXPECT_FALSE(page()->busy());
}

// The file is read while the document can still be edited and saved. A save makes the two versions
// one, and what was read before it is the old file: taken as a change it would undo the person's.
TEST_F(MergeTest, ASaveWhileTheFileIsReadEndsTheMerge) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    messages_.clear();
    g_signal_emit_by_name(merge_button(), "clicked");
    page()->save(path_, list_.find(id_)->format, true); // begins before the read has ended
    ASSERT_TRUE(pump_until([this] { return !external_->busy() && !page()->busy(); }));
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_EQ(read_file(path_), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_NE(messages_.back().find("Could not merge"), std::string::npos) << messages_.back();
}

// What a merge finds is for the text it was given: Replace or a word's correction in the same
// moment would send its edits to the wrong places.
TEST_F(MergeTest, ATextChangedWhileItIsWorkedOutIsLeftAsItIs) {
    type_over(1, "mine");
    const vermilion::FileStamp before = page()->baseline()->stamp;
    const std::optional<vermilion::MergeTexts> texts = page()->begin_merge();
    ASSERT_TRUE(texts.has_value());
    EXPECT_TRUE(page()->busy());
    type_over(0, "a longer first line"); // past the lock, as Replace would
    vermilion::FileStamp stamp;
    stamp.size = 1;
    const vermilion::FileText theirs{std::make_shared<const std::string>("x\n"), {}};
    EXPECT_FALSE(page()->end_merge(vermilion::GatheredEdits{{{0, 1, "x"}}, {}}, stamp, theirs));
    EXPECT_FALSE(page()->busy());
    EXPECT_EQ(text(), "a longer first line\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_EQ(page()->baseline()->stamp.hash, before.hash);
    EXPECT_NE(page()->merge_base(), theirs.text);
}

// A file with a byte-order mark counts as UTF-8 even when it is not: its lines cannot go into the
// text, and must not take the place of others.
TEST_F(MergeTest, RefusedWhenTheFileIsNotValidAfterItsByteOrderMark) {
    gtk_text_buffer_set_text(buffer(), "\uFEFF1\n2\n3\n4\n", -1);
    ASSERT_TRUE(save_and_wait());
    type_over(1, "mine");
    others_write("\xEF\xBB\xBF"
                 "1\n2\n3\nfo\xFFur\n");
    merge();
    EXPECT_EQ(text(), "\uFEFF1\nmine\n3\n4\n");
    EXPECT_NE(messages_.back().find("is not valid UTF-8"), std::string::npos) << messages_.back();
    EXPECT_FALSE(page()->busy());
}

// A file that has grown past what is merged is not read at all: this one has no blocks on the disk
// and would not fit in the memory.
// A program that writes in place empties the file first. Merged at that moment, the text would lose
// every line that the person had not touched.
TEST_F(MergeTest, RefusedWhileTheFileIsEmptiedAndWrittenAgain) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    ASSERT_TRUE(pump_until([this] { return !external_->busy(); }));
    write_file(path_, "");
    std::thread writer([path = path_] {
        g_usleep(15000);
        write_file(path, "1\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    });
    merge();
    writer.join();
    EXPECT_EQ(messages_.back(), vermilion::merge_failed_message(
                                    "a.txt", "The file is being written. Try again in a moment."));
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\n8\nnine\n");
}

TEST_F(MergeTest, RefusedWhenTheFileHasGrownHuge) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    std::error_code error;
    fs::resize_file(path_, std::uintmax_t{1} << 40, error);
    if (error) {
        GTEST_SKIP() << "no sparse file here: " << error.message();
    }
    merge();
    EXPECT_NE(messages_.back().find("over 10 MB"), std::string::npos) << messages_.back();
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
}

TEST_F(MergeTest, TheOtherLineEndingsOfTheFileAreTold) {
    type_over(1, "mine");
    others_write("1\r\n2\r\n3\r\n4\r\nfive\r\n6\r\n7\r\n8\r\n9\r\n");
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\n8\n9\n");
    EXPECT_EQ(messages_.back(), "Merged \u201ca.txt\u201d: 1 change taken from disk. The file has "
                                "CRLF line endings now; a save writes LF.");
    // Known from now on, so not told again.
    others_write("1\r\n2\r\n3\r\n4\r\nfive\r\n6\r\n7\r\n8\r\nnine\r\n");
    merge();
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 1, 0));
}

TEST_F(MergeTest, NotOfferedForADocumentReopenedInAnotherEncoding) {
    type_over(1, "mine");
    list_.set_encoding_chosen(id_, true);
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    EXPECT_EQ(merge_button(), nullptr);
}

// The window's commands follow the lock: told when it begins and when it ends, whatever the merge
// has found.
TEST_F(MergeTest, TheWindowIsToldOfTheLockAndOfItsEnd) {
    type_over(1, "mine");
    others_write("1\ntheirs\n3\n4\n5\n6\n7\n8\n9\n");
    busy_when_told_.clear();
    merge();
    ASSERT_GE(busy_when_told_.size(), 2u);
    EXPECT_TRUE(busy_when_told_.front());
    EXPECT_FALSE(busy_when_told_.back());
    others_write("1\ntheirs\n3\n4\nf\xFCnf\n6\n7\n8\n9\n");
    busy_when_told_.clear();
    merge();
    EXPECT_NE(messages_.back().find("Could not merge"), std::string::npos);
    ASSERT_FALSE(busy_when_told_.empty());
    EXPECT_FALSE(busy_when_told_.back());
}

// Many edits are one change for everybody who listens to the document.
TEST_F(MergeTest, ManyChangesAreToldOnce) {
    std::string base;
    std::string disk;
    for (int i = 0; i < 4000; ++i) {
        base += std::to_string(i) + "\n";
        disk += (i % 2 == 0 ? "new " : "") + std::to_string(i) + "\n";
    }
    const std::string end = "a\nb\nc\n";
    gtk_text_buffer_set_text(buffer(), (base + end).c_str(), -1);
    ASSERT_TRUE(save_and_wait());
    type_over(4002, "mine");
    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_line_offset(buffer(), &cursor, 2001, 2);
    gtk_text_buffer_place_cursor(buffer(), &cursor);
    others_write(disk + end);
    busy_when_told_.clear();
    merge();
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 2000, 0));
    EXPECT_LT(busy_when_told_.size(), 20u);
    EXPECT_EQ(text(), disk + "a\nb\nmine\n");
    // The cursor is still in its line, though that went out and in again with a large piece.
    gtk_text_buffer_get_iter_at_mark(buffer(), &cursor, gtk_text_buffer_get_insert(buffer()));
    EXPECT_EQ(gtk_text_iter_get_line(&cursor), 2001);
    EXPECT_EQ(gtk_text_iter_get_line_offset(&cursor), 2);
    int undone = 0;
    const gulong heard = g_signal_connect_swapped(
        buffer(), "delete-range", G_CALLBACK(+[](int* count) { ++*count; }), &undone);
    gtk_text_buffer_undo(buffer());
    g_signal_handler_disconnect(buffer(), heard);
    EXPECT_LE(undone, 200);
    EXPECT_EQ(text(), base + "a\nb\nmine\n");
}

TEST_F(MergeTest, ATabClosedMeanwhileIsNoHarm) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n");
    g_signal_emit_by_name(merge_button(), "clicked");
    tabs_->close(id_);
    spin(200);
    EXPECT_FALSE(external_->busy());
    EXPECT_EQ(list_.find(id_), nullptr);
}

} // namespace
