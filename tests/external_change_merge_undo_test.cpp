// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for what follows a Merge: an Undo of any kind makes the next save ask, until a save has
// gone well (LB-56). On a real display.

#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string>

#include "merge_test_util.h"
#include "ui/editor_page.h"

using namespace merge_test; // NOLINT: the names of the fixture

namespace {

// One Undo takes the merge back, and with it what the page knew of the file: the bar is there
// again, and a save asks before it writes over the other program's work.
TEST_F(MergeTest, OneUndoTakesItBackAndTheSaveAsksAgain) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    merge();
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_TRUE(modified());
    EXPECT_TRUE(pump_until([this] { return page()->banner_visible(); }));
    EXPECT_NE(merge_button(), nullptr);
    saves_->save(id_);
    press("Cancel");
    EXPECT_EQ(read_file(path_), "1\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    // Merged once more it is as before.
    merge();
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\n8\nnine\n");
    EXPECT_TRUE(save_and_wait());
}

// GTK does not tell what an Undo took back, so any Undo after a merge brings the question back,
// once too often here. The next merge finds everything in the text.
TEST_F(MergeTest, AnyUndoAfterAMergeMakesTheSaveAsk) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    type_over(7, "more of mine");
    EXPECT_FALSE(page()->banner_visible());
    gtk_text_buffer_undo(buffer());
    const std::string merged = "1\nmine\n3\n4\nfive\n6\n7\n8\n9\n";
    EXPECT_EQ(text(), merged);
    expect_a_question("an edit of the person's was undone");
    merge();
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 0, 0));
    EXPECT_EQ(text(), merged);
    EXPECT_FALSE(page()->banner_visible());
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), merged);
}

TEST_F(MergeTest, TwoMergesAreTakenBackOneByOne) {
    type_over(0, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    merge();
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 1, 0));
    EXPECT_EQ(text(), "mine\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), "mine\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    expect_a_question("one of them");
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), "mine\n2\n3\n4\n5\n6\n7\n8\n9\n");
    expect_a_question("both");
    EXPECT_TRUE(pump_until([this] { return page()->banner_visible(); }));
    merge();
    EXPECT_EQ(text(), "mine\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
}

// A save makes the text and the file one: what an Undo takes back then was the person's to take
// back, and the file has not changed since.
TEST_F(MergeTest, AnUndoBehindAMergeThatWasSavedAsksNothing) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    ASSERT_TRUE(save_and_wait());
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return !external_->busy(); }));
    EXPECT_FALSE(page()->banner_visible());
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
}

TEST_F(MergeTest, NotOfferedOverASaveThatWentWrong) {
    type_over(1, "mine");
    keep_wrong();
    EXPECT_FALSE(save_and_wait());
    ASSERT_TRUE(pump_until([this] { return page()->banner_visible() && !external_->busy(); }));
    EXPECT_EQ(merge_button(), nullptr);
    // Nor when the file changes once more: what both started from is not known.
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    EXPECT_EQ(page()->banner_text(), vermilion::banner_text(BannerKind::Changed, "a.txt"));
    EXPECT_EQ(merge_button(), nullptr);
}

// Without an Undo since, the next save asks no more than after any save that went wrong, also when
// one came before that save.
TEST_F(MergeTest, ASaveThatWentWrongAsksNothingByItself) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    gtk_text_buffer_undo(buffer());
    keep_wrong();
    saves_->save(id_);
    press("Save Anyway");
    ASSERT_TRUE(pump_until(
        [this] { return page()->banner_text().find("was saved") != std::string::npos; }));
    ASSERT_TRUE(pump_until([this] { return !page()->busy() && !external_->busy(); }));
    keep_right();
    EXPECT_TRUE(save_and_wait());
}

// A Redo brings the text back but not the knowledge: once more too often, and simple.
TEST_F(MergeTest, ARedoDoesNotTakeTheQuestionAway) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    for (int i = 0; i < 3; ++i) {
        gtk_text_buffer_undo(buffer());
        gtk_text_buffer_redo(buffer());
        EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\n8\n9\n");
    }
    expect_a_question("undone and made again");
    merge();
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), "1\nmine\n3\n4\nfive\n6\n7\n8\n9\n");
}

// A merge that kept the person's line and took nothing: behind the Undo stands the old text, and
// the file holds another.
TEST_F(MergeTest, AnUndoAfterAMergeThatTookNothingAsks) {
    type_over(1, "mine");
    others_write("1\ntheirs\n3\n4\n5\n6\n7\n8\n9\n");
    merge();
    EXPECT_EQ(messages_.back(), vermilion::merged_message("a.txt", 0, 1));
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), kBase);
    EXPECT_TRUE(modified()) << "the file holds something else";
    type_over(5, "typed");
    expect_a_question("typed after the Undo");
    gtk_text_buffer_undo(buffer());
    gtk_text_buffer_redo(buffer());
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), kBase) << "no reload has come";
    expect_a_question("back and forth");
}

// What is typed right behind what was typed before a merge without edits is one step with it for
// GTK, and one Undo takes both back.
TEST_F(MergeTest, WhatIsTypedOnAfterAMergeThatTookNothing) {
    type_over(1, "");
    type("a");
    type("b");
    others_write("1\ntheirs\n3\n4\n5\n6\n7\n8\n9\n");
    merge();
    type("c");
    EXPECT_EQ(page()->banner_text(), vermilion::undecided_text("a.txt", 1, false));
    gtk_text_buffer_undo(buffer());
    ASSERT_TRUE(pump_until([this] { return merge_button() != nullptr; })); // changed on disk again
    expect_a_question("one Undo");
    for (int i = 0; i < 4; ++i) {
        gtk_text_buffer_undo(buffer());
    }
    EXPECT_EQ(text(), kBase);
    EXPECT_TRUE(modified());
    expect_a_question("all of it");
}

// GTK 4.14 joins what is typed after an Undo and a Redo with the step before, and one Undo takes
// both back. With two Undos and one Redo before it, the text came to be the merged one though the
// merge was undone: no comparing of texts could tell, and the other program's line was lost.
TEST_F(MergeTest, WhatIsTypedAfterARedoDoesNotHideAnything) {
    for (const bool kept : {false, true}) {
        for (const int undos : {1, 2, 3}) {
            const std::string note = (kept ? "kept, " : "taken, ") + std::to_string(undos);
            type_over(1, "mine");
            others_write(kept ? "1\ntheirs\n3\n4\n5\n6\n7\n8\n9\n"
                              : "1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
            merge();
            for (int i = 0; i < undos; ++i) {
                gtk_text_buffer_undo(buffer());
            }
            gtk_text_buffer_redo(buffer());
            type("x");
            gtk_text_buffer_undo(buffer());
            type_over(8, "typed");
            expect_a_question(note);
            // Again from the start.
            saves_->save(id_);
            press("Save Anyway");
            ASSERT_TRUE(pump_until([this] { return !modified() && !page()->busy(); }));
            spin(50); // the save's end
            gtk_text_buffer_set_text(buffer(), kBase, -1);
            ASSERT_TRUE(save_and_wait());
        }
    }
}

// Another program writes the file while it is saved: the person hears of it, and the next save
// writes over it. After an Undo that save would take the merged lines from the file: it asks.
TEST_F(MergeTest, AnUndoAfterASaveThatWentWrongAsks) {
    type_over(1, "mine");
    const std::string disk = "1\n2\n3\n4\nfive\n6\n7\n8\n9\n";
    others_write(disk);
    merge();
    after_write([path = path_, disk] { write_file(path, disk); });
    EXPECT_FALSE(save_and_wait());
    ASSERT_TRUE(pump_until([this] { return page()->banner_visible() && !external_->busy(); }));
    EXPECT_EQ(page()->banner_text(), vermilion::banner_text(BannerKind::NotAsSaved, "a.txt"));
    gtk_text_buffer_undo(buffer());
    expect_a_question("undone after the save");
    keep_right();
    saves_->save(id_);
    press("Save Anyway");
    EXPECT_TRUE(pump_until([this] { return !modified() && !page()->busy(); }));
}

// The Undo comes while the file is read back, in time or late.
TEST_F(MergeTest, AnUndoWhileTheSaveIsReadBackAsks) {
    for (const bool late : {false, true}) {
        type_over(1, late ? "mine too" : "mine");
        const std::string disk =
            late ? "1\n2\n3\n4\n5\n6\nseven\n8\n9\n" : "1\n2\n3\n4\nfive\n6\n7\n8\n9\n";
        others_write(disk);
        merge();
        auto written = std::make_shared<std::atomic<bool>>(false);
        auto go = std::make_shared<std::atomic<bool>>(false);
        page()->set_saved_checker(
            [disk, written, go](const std::string& path, const std::string& saved,
                                const vermilion::TextFormat& format) {
                write_file(path, disk);
                *written = true;
                while (!*go) {
                    g_usleep(1000);
                }
                return vermilion::check_saved_file(path, saved, format);
            },
            late ? 30 : 20000);
        std::optional<bool> ended;
        saves_->save(id_, [&ended](bool ok) { ended = ok; });
        ASSERT_TRUE(pump_until([&] { return written->load() && (!late || ended.has_value()); }));
        gtk_text_buffer_undo(buffer());
        *go = true;
        ASSERT_TRUE(pump_until([&ended] { return ended.has_value(); }));
        EXPECT_EQ(ended, false);
        spin(100); // the late answer
        expect_a_question(late ? "late" : "in time");
        // Again from the start.
        page()->set_saved_checker(vermilion::check_saved_file);
        saves_->save(id_);
        press("Save Anyway");
        ASSERT_TRUE(pump_until([this] { return !modified() && !page()->busy(); }));
        spin(50); // the save's end
        gtk_text_buffer_set_text(buffer(), kBase, -1);
        ASSERT_TRUE(save_and_wait());
    }
}

// Keep mine answers for the text as it was then: every Undo after it asks again.
TEST_F(MergeTest, AnUndoAfterKeepMineAsksToo) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    type_over(6, "more of mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\nnine\n");
    for (int i = 0; i < 2; ++i) {
        ASSERT_TRUE(pump_until([this] { return page()->banner_visible() && !external_->busy(); }));
        g_signal_emit_by_name(button_in(page()->widget(), "Keep mine"), "clicked");
        ASSERT_TRUE(pump_until([this] { return !page()->banner_visible() && !external_->busy(); }));
        gtk_text_buffer_undo(buffer());
        expect_a_question(std::to_string(i));
    }
    EXPECT_EQ(text(), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
}

// Under another name the document has another file: the one that was merged is as it was.
TEST_F(MergeTest, AnUndoAfterASaveUnderAnotherNameAsksNothing) {
    type_over(1, "mine");
    const std::string disk = "1\n2\n3\n4\nfive\n6\n7\n8\n9\n";
    others_write(disk);
    merge();
    const std::string other = folder_ + "/b.txt";
    page()->save(other, list_.find(id_)->format, false);
    ASSERT_TRUE(pump_until([this] { return !page()->busy(); }));
    gtk_text_buffer_undo(buffer());
    page()->save(other, list_.find(id_)->format, false);
    ASSERT_TRUE(pump_until([this] { return !page()->busy(); }));
    EXPECT_EQ(outcomes_.back(), vermilion::ui::DocumentSaver::Outcome::Saved);
    EXPECT_EQ(read_file(other), "1\nmine\n3\n4\n5\n6\n7\n8\n9\n");
    EXPECT_EQ(read_file(path_), disk);
}

// The same when that save went wrong: the page knows the new file, not the merged one.
TEST_F(MergeTest, AnUndoAfterAWrongSaveUnderAnotherNameKeepsTheNewFile) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    const std::string other = folder_ + "/b.txt";
    after_write([other] { write_file(other, "wrong\n"); });
    page()->save(other, list_.find(id_)->format, false);
    ASSERT_TRUE(pump_until([this] { return !page()->busy(); }));
    gtk_text_buffer_undo(buffer());
    ASSERT_TRUE(page()->baseline().has_value());
    EXPECT_EQ(page()->baseline()->path, other);
}

// What is undone after a reload was typed after it.
TEST_F(MergeTest, AReloadEndsTheAsking) {
    type_over(1, "mine");
    others_write("1\n2\n3\n4\nfive\n6\n7\n8\n9\n");
    merge();
    type_over(6, "more of mine");
    const std::string disk = "1\n2\n3\n4\nfive\n6\n7\n8\nnine\n";
    others_write(disk);
    g_signal_emit_by_name(button_in(page()->widget(), "Reload"), "clicked");
    ASSERT_TRUE(pump_until([&] { return page()->quiet() && !external_->busy(); }));
    ASSERT_EQ(text(), disk);
    type_over(1, "typed");
    type_over(2, "typed too");
    gtk_text_buffer_undo(buffer());
    spin(100);
    EXPECT_FALSE(page()->banner_visible());
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), "1\ntyped\n3\n4\nfive\n6\n7\n8\nnine\n");
}

} // namespace
