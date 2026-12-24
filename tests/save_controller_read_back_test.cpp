// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for a save whose file, read back, does not hold what was saved (LB-49): the document counts
// as edited, no tab and no window closes over it, and Save Again mends it. Also what a person does
// while the file is read back, and the bar, with the real controller and host. On a real display.

#include <gtest/gtest.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "read_back_test_util.h"

using namespace read_back_test; // NOLINT: the names of the fixture

TEST_F(ReadBackTest, AGoodSaveIsToldAsSaved) {
    std::optional<bool> saved;
    saves_->save(id_, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_TRUE(*saved);
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_TRUE(told_.empty());
    EXPECT_EQ(read_file(path_), "two\none\n");
}

TEST_F(ReadBackTest, AWrongFileKeepsTheTextAndSaysSo) {
    keep_wrong();
    saves_->save(id_);
    ASSERT_TRUE(pump_until([this] { return !told_.empty(); }));
    expect_text_kept();
    // Saved again on a disk that keeps it: no question about the change on the disk.
    keep_right();
    std::optional<bool> saved;
    saves_->save(id_, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_TRUE(*saved);
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_EQ(read_file(path_), "two\none\n");
    EXPECT_EQ(told_.size(), 1u);
}

TEST_F(ReadBackTest, ATabDoesNotCloseOverAWrongFile) {
    keep_wrong();
    saves_->request_close(id_);
    press("Save");
    ASSERT_TRUE(pump_until([this] { return !told_.empty(); }));
    for (int i = 0; i < 50; ++i) {
        g_main_context_iteration(nullptr, FALSE);
    }
    expect_text_kept();
}

TEST_F(ReadBackTest, ATabClosesOverAGoodFile) {
    saves_->request_close(id_);
    press("Save");
    EXPECT_TRUE(pump_until([this] { return list_.find(id_) == nullptr; }));
    EXPECT_EQ(read_file(path_), "two\none\n");
}

TEST_F(ReadBackTest, TheWindowDoesNotCloseOverAWrongFile) {
    keep_wrong();
    bool quit = false;
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Save");
    ASSERT_TRUE(pump_until([this] { return !told_.empty(); }));
    for (int i = 0; i < 50; ++i) {
        g_main_context_iteration(nullptr, FALSE);
    }
    EXPECT_FALSE(quit);
    expect_text_kept();
    // The next quit asks again, and goes once the file is right.
    keep_right();
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Save");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    EXPECT_EQ(read_file(path_), "two\none\n");
}

// A file that is gone right after its save, or cannot be read: the text may exist nowhere else.
TEST_F(ReadBackTest, AFileThatCannotBeReadBackIsSaid) {
    after_write([path = path_] {
        std::error_code error;
        fs::remove(path, error);
    });
    std::optional<bool> saved;
    saves_->save(id_, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_FALSE(*saved);
    EXPECT_TRUE(list_.find(id_)->modified);
    EXPECT_TRUE(told_.empty());
    EXPECT_EQ(messages_.back(), vermilion::not_read_back_message("a.txt"));
}

// Ctrl+S, then Ctrl+W before the file is read back: the close waits for the save, and is given up
// because the file is wrong.
TEST_F(ReadBackTest, ACloseRightAfterASaveWaitsForIt) {
    keep_wrong_slowly();
    saves_->save(id_);
    saves_->request_close(id_);
    EXPECT_EQ(messages_.back(), vermilion::busy_message("a.txt"));
    spin(300);
    ASSERT_NE(list_.find(id_), nullptr);
    *go_ = true;
    ASSERT_TRUE(pump_until([this] { return !told_.empty(); }));
    spin(200);
    expect_text_kept();
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
}

TEST_F(ReadBackTest, ACloseRightAfterAGoodSaveCloses) {
    saves_->save(id_);
    saves_->request_close(id_);
    EXPECT_TRUE(pump_until([this] { return list_.find(id_) == nullptr; }));
    EXPECT_EQ(read_file(path_), "two\none\n");
}

TEST_F(ReadBackTest, AQuitRightAfterASaveWaitsForIt) {
    keep_wrong_slowly();
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    spin(200);
    EXPECT_FALSE(quit);
    *go_ = true;
    ASSERT_TRUE(pump_until([this] { return !told_.empty(); }));
    spin(200);
    EXPECT_FALSE(quit);
    expect_text_kept();
    // The quit was given up; the next one asks.
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Close Without Saving");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
}

// A save that does not end (here its file is not read back) holds a quit up for a while only: then
// the usual question is asked, whose Close Without Saving goes on.
TEST_F(ReadBackTest, ASaveThatDoesNotEndCannotStopAQuit) {
    keep_wrong_slowly();
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    press("Close Without Saving");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    *go_ = true;
}

// A tab closed without saving while a save of it runs: that save never ends in the controller, and
// no later quit waits for it.
TEST_F(ReadBackTest, ATabClosedDuringItsSaveHoldsNoQuitUp) {
    keep_wrong_slowly();
    saves_->request_close(id_);
    ASSERT_TRUE(pump_until([] { return question_button("Close Without Saving") != nullptr; }));
    saves_->save(id_);
    press("Close Without Saving");
    ASSERT_TRUE(pump_until([this] { return list_.find(id_) == nullptr; }));
    *go_ = true;
    bool quit = false;
    const gint64 start = g_get_monotonic_time();
    saves_->ask_before_quit([&quit] { quit = true; });
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    EXPECT_LT(g_get_monotonic_time() - start, static_cast<gint64>(kShortLimitMs) * 1000);
}

// The file changed on the disk before the save: its question comes alone, and a close asked for
// meanwhile waits for its answer.
TEST_F(ReadBackTest, OneQuestionAtATime) {
    write_file(path_, "somebody else\n");
    saves_->save(id_);
    saves_->request_close(id_);
    ASSERT_TRUE(pump_until([] { return question_button("Save Anyway") != nullptr; }));
    spin(200);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    press("Save Anyway");
    EXPECT_TRUE(pump_until([this] { return list_.find(id_) == nullptr; }));
    EXPECT_EQ(read_file(path_), "two\none\n");
}

// The question about a file changed on the disk is cancelled: nothing is saved, so a quit that
// waited for the save is given up, and the next one asks.
TEST_F(ReadBackTest, AQuitThatWaitedForACancelledSaveIsGivenUp) {
    write_file(path_, "somebody else\n");
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Cancel");
    spin(kShortLimitMs + 200); // past the time that a quit waits for a save
    EXPECT_FALSE(quit);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    EXPECT_EQ(read_file(path_), "somebody else\n");
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Close Without Saving");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
}

// The answer comes after the limit: the document is edited until then, and saved from then on.
TEST_F(ReadBackTest, ALateAnswerIsTold) {
    tabs_->editor(id_)->set_saved_checker(
        [go = go_](const std::string& path, const std::string& text,
                   const vermilion::TextFormat& format) {
            while (!*go) {
                g_usleep(1000);
            }
            return vermilion::check_saved_file(path, text, format);
        },
        50);
    std::optional<bool> saved;
    saves_->save(id_, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_FALSE(*saved);
    EXPECT_TRUE(list_.find(id_)->modified);
    EXPECT_EQ(messages_.back(), vermilion::not_read_back_message("a.txt"));
    *go_ = true;
    ASSERT_TRUE(pump_until([this] { return !list_.find(id_)->modified; }));
    EXPECT_EQ(messages_.back(), vermilion::saved_message("a.txt"));
}

TEST_F(ReadBackTest, AQuitRightAfterAGoodSaveQuits) {
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    EXPECT_EQ(read_file(path_), "two\none\n");
}

// The text changes between the end of the save in the page and its ending in the controller, which
// runs from an idle callback, later than a key: it counts as edited, so the tab stays.
TEST_F(ReadBackTest, AnEditBeforeTheEndingIsAnEdit) {
    saves_->request_close(id_);
    press("Save");
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->saving(); }));
    while (tabs_->editor(id_)->saving()) {
        g_main_context_iteration(nullptr, TRUE);
    }
    ASSERT_NE(tabs_->editor(id_), nullptr);
    gtk_text_buffer_insert_at_cursor(GTK_TEXT_BUFFER(tabs_->editor(id_)->buffer()), "x", -1);
    saves_->save(id_); // refused: the first one has its ending to come
    spin(300);
    ASSERT_NE(list_.find(id_), nullptr);
    EXPECT_TRUE(list_.find(id_)->modified);
    EXPECT_EQ(read_file(path_), "two\none\n");
    // Nothing is stuck: the next save goes.
    std::optional<bool> saved;
    saves_->save(id_, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_TRUE(*saved);
}

// Save As is the way out of a bad disk: the text goes to a good file and the bar with it.
TEST_F(ReadBackTest, TheBarGoesWithASaveToAnotherFile) {
    save_wrong_with_the_bar();
    keep_right();
    std::optional<bool> saved;
    saves_->save_to(id_, folder_ + "/b.txt", [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_TRUE(*saved);
    EXPECT_FALSE(tabs_->editor(id_)->banner_visible());
    EXPECT_EQ(list_.find(id_)->path, folder_ + "/b.txt");
    EXPECT_EQ(read_file(folder_ + "/b.txt"), "two\none\n");
}

// Save As to a disk that keeps something else: the document is that file's now, and Save Again
// goes to it.
TEST_F(ReadBackTest, ASaveAsThatGoesWrongIsMendedByTheBar) {
    watch();
    const std::string other = folder_ + "/b.txt";
    after_write([other] { write_file(other, "wrong\n"); });
    saves_->save_to(id_, other);
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->banner_visible(); }));
    EXPECT_EQ(list_.find(id_)->path, other);
    EXPECT_TRUE(list_.find(id_)->modified);
    // A page that is busy keeps its bar: nothing is saved.
    tabs_->editor(id_)->set_locked(true);
    g_signal_emit_by_name(button_in(tabs_->widget(), "Save Again"), "clicked");
    spin(100);
    EXPECT_TRUE(tabs_->editor(id_)->banner_visible());
    tabs_->editor(id_)->set_locked(false);
    keep_right();
    g_signal_emit_by_name(button_in(tabs_->widget(), "Save Again"), "clicked");
    ASSERT_TRUE(pump_until([this] { return !tabs_->editor(id_)->banner_visible(); }));
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_EQ(read_file(other), "two\none\n");
    EXPECT_EQ(messages_.back(), vermilion::saved_message("b.txt"));
}

// Reload would put the wrong file over the text, so it asks.
TEST_F(ReadBackTest, ReloadOfTheBarAsksFirst) {
    save_wrong_with_the_bar();
    g_signal_emit_by_name(button_in(tabs_->widget(), "Reload"), "clicked");
    ASSERT_TRUE(pump_until([] { return question_button("Discard and Reload") != nullptr; }));
    EXPECT_EQ(tabs_->editor(id_)->text(), "two\none\n");
    press("Discard and Reload");
    EXPECT_TRUE(pump_until([this] { return tabs_->editor(id_)->text() == "wrong\n"; }));
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->quiet(); }));
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_FALSE(tabs_->editor(id_)->banner_visible());
}

// The file goes and comes back, or another program writes it: nothing is reloaded by itself.
TEST_F(ReadBackTest, NothingIsReloadedOverAWrongSave) {
    save_wrong_with_the_bar();
    fs::remove(path_);
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return list_.find(id_)->deleted_on_disk; }));
    write_file(path_, "somebody else's\n");
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->banner_visible(); }));
    EXPECT_EQ(tabs_->editor(id_)->text(), "two\none\n");
}
