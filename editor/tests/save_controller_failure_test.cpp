// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the saves that go wrong in other ways than a file that holds something else (LB-49):
// one that fails half way, an answer after the limit, a disk that hangs at a quit, and what is
// chosen or typed meanwhile. No text and no choice is lost, and one question is asked at a time.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "read_back_test_util.h"
#include "ui/editor_page.h"
#include "ui/format_commands.h"

using namespace read_back_test; // NOLINT: the names of the fixture

namespace {

using vermilion::ui::EditorPage;

// A disk that is full once a file has `bytes` bytes, for as long as this object lives.
class FullDisk {
public:
    explicit FullDisk(rlim_t bytes) {
        old_handler_ = std::signal(SIGXFSZ, SIG_IGN);
        getrlimit(RLIMIT_FSIZE, &old_);
        const rlimit limit{bytes, old_.rlim_max};
        setrlimit(RLIMIT_FSIZE, &limit);
    }
    ~FullDisk() {
        setrlimit(RLIMIT_FSIZE, &old_);
        std::signal(SIGXFSZ, old_handler_);
    }
    FullDisk(const FullDisk&) = delete;
    FullDisk& operator=(const FullDisk&) = delete;

private:
    rlimit old_{};
    void (*old_handler_)(int) = SIG_DFL;
};

class SaveFailureTest : public ReadBackTest {
protected:
    // A document of 45,000 bytes, with no edits, whose file has a second name when `linked`: GIO
    // then writes it in place, so that both names stay one file.
    void open_long(bool linked) {
        text_.clear();
        for (int i = 0; i < 3000; ++i) {
            text_ += "a line of work\n";
        }
        real_ = folder_ + "/long.txt";
        path_ = real_;
        write_file(real_, text_);
        if (linked) {
            fs::create_hard_link(real_, folder_ + "/second.txt");
        }
        open();
        gtk_text_buffer_undo(buffer()); // the words that open() types
        ASSERT_FALSE(list_.find(id_)->modified);
    }

    void fail_on_a_full_disk() {
        outcomes_.clear();
        const FullDisk full(8192);
        EXPECT_FALSE(save_and_wait());
        EXPECT_EQ(outcomes_, std::vector<DocumentSaver::Outcome>{DocumentSaver::Outcome::Failed});
    }

    // Another tab, and back: the moment at which a file that changed is looked at.
    void leave_and_come_back() {
        const DocumentId here = id_;
        tabs_->add_untitled();
        external_->follow_active();
        spin(100);
        tabs_->select(here);
        external_->follow_active();
        spin(400);
    }

    vermilion::ui::FormatCommands formats() {
        return vermilion::ui::FormatCommands(
            parent_, list_, *tabs_,
            {[] {}, [this](const std::string& text) { messages_.push_back(text); }, {}});
    }

    std::string text_;
    std::string real_;
};

// The file is cut short, so the text in the tab is the only whole one: it is never taken for saved,
// never replaced, and a close asks.
TEST_F(SaveFailureTest, AFailedSaveThatCutTheFileLeavesTheTextEdited) {
    open_long(true);
    watch();
    fail_on_a_full_disk();
    ASSERT_LT(read_file(real_).size(), text_.size());
    EXPECT_TRUE(list_.find(id_)->modified);
    leave_and_come_back();
    EXPECT_EQ(tabs_->editor(id_)->text(), text_);
    EXPECT_TRUE(list_.find(id_)->modified);
    saves_->request_close(id_);
    press("Cancel");
    // With room on the disk again the next save asks nothing.
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(real_), text_);
    EXPECT_FALSE(list_.find(id_)->modified);
}

// Another program wrote the file while a save failed: that is no rest of the save, and neither is
// what comes later. Every save asks before it writes over it, and the bar is there.
TEST_F(SaveFailureTest, AFailedSaveDoesNotForgetWhatOthersWrote) {
    open_long(false);
    watch();
    gtk_text_buffer_insert_at_cursor(buffer(), "x", -1);
    after_write([path = path_] { write_file(path, "theirs\n"); });
    fail_on_a_full_disk();
    keep_right();
    for (const char* disk : {"theirs\n", "theirs, once more\n"}) {
        if (read_file(path_) != disk) {
            write_file(path_, disk);
        }
        saves_->save(id_);
        press("Cancel");
        ASSERT_TRUE(pump_until([this] { return !tabs_->editor(id_)->busy(); }));
        EXPECT_EQ(read_file(path_), disk);
    }
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->banner_visible(); }));
    EXPECT_EQ(tabs_->editor(id_)->banner_text(),
              vermilion::banner_text(BannerKind::Changed, "a.txt"));
    EXPECT_TRUE(list_.find(id_)->modified);
}

// A share that is gone when a save fails, and back with another text later.
TEST_F(SaveFailureTest, AFailedSaveOfAFileThatCannotBeReadAsksLater) {
    open_long(false);
    tabs_->editor(id_)->set_saved_checker(
        [](const std::string&, const std::string&, const vermilion::TextFormat&) {
            return vermilion::SavedCheck{};
        });
    fail_on_a_full_disk();
    EXPECT_TRUE(list_.find(id_)->modified) << "the file is not known to be whole";
    keep_right();
    write_file(path_, "theirs\n");
    saves_->save(id_);
    press("Cancel");
    EXPECT_EQ(read_file(path_), "theirs\n");
}

// The same bytes with another time are no change.
TEST_F(SaveFailureTest, AFileTouchedWhileASaveFailedIsAsItWas) {
    open_long(false);
    after_write([path = path_] {
        fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(5));
    });
    fail_on_a_full_disk();
    EXPECT_FALSE(list_.find(id_)->modified);
    keep_right();
    EXPECT_TRUE(save_and_wait());
}

TEST_F(SaveFailureTest, UndoAfterAFailedSaveThatCutTheFileIsNoCleanText) {
    open_long(true);
    gtk_text_buffer_insert_at_cursor(buffer(), "x", -1);
    fail_on_a_full_disk();
    ASSERT_LT(read_file(real_).size(), text_.size());
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(tabs_->editor(id_)->text(), text_);
    EXPECT_TRUE(list_.find(id_)->modified);
}

// A symbolic link stays one, and the file it leads to is replaced whole, as any other file is
// (LB-53): a save that fails half way leaves the old text in it.
TEST_F(SaveFailureTest, AFailedSaveThroughALinkLeavesTheFileWhole) {
    open_long(false);
    path_ = folder_ + "/config/link.txt";
    fs::create_directory(folder_ + "/config");
    fs::create_symlink("../long.txt", path_);
    open();
    fail_on_a_full_disk();
    EXPECT_EQ(read_file(real_), text_);
    EXPECT_TRUE(save_and_wait());
    EXPECT_TRUE(fs::is_symlink(path_));
    EXPECT_EQ(fs::read_symlink(path_), "../long.txt");
    EXPECT_EQ(read_file(real_), "two\n" + text_);
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_EQ(list_.find(id_)->path, path_);
    // The page still knows its file by the link: the next save has nothing to ask.
    gtk_text_buffer_insert_at_cursor(buffer(), "three\n", -1);
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(real_), "two\nthree\n" + text_);
    EXPECT_TRUE(fs::is_symlink(path_));
}

// GFile reads ".." from the text of a path, the system from where a linked folder leads: a save
// must not end in another folder's file of the same name.
TEST_F(SaveFailureTest, ALinkBelowALinkedFolderEndsInItsOwnFile) {
    fs::create_directories(folder_ + "/app/releases/42");
    fs::create_directories(folder_ + "/app/shared");
    fs::create_directories(folder_ + "/shared");
    write_file(folder_ + "/app/shared/c.txt", "one\n");
    write_file(folder_ + "/shared/c.txt", "somebody else's\n");
    fs::create_symlink("releases/42", folder_ + "/app/current");
    fs::create_symlink("../../shared/c.txt", folder_ + "/app/releases/42/c.txt");
    path_ = folder_ + "/app/current/c.txt";
    open();
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(folder_ + "/app/shared/c.txt"), "two\none\n");
    EXPECT_EQ(read_file(folder_ + "/shared/c.txt"), "somebody else's\n");
    EXPECT_TRUE(fs::is_symlink(path_));
}

TEST_F(SaveFailureTest, ALinkThatLeadsNowhereGetsItsFile) {
    const std::string link = folder_ + "/loose.txt";
    fs::create_symlink("made.txt", link);
    std::optional<bool> saved;
    saves_->save_to(id_, link, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_TRUE(*saved);
    EXPECT_TRUE(fs::is_symlink(link));
    EXPECT_EQ(read_file(folder_ + "/made.txt"), "two\none\n");
}

// A file that the save did not reach is still the document's: nothing is marked.
TEST_F(SaveFailureTest, AFailedSaveThatLeftTheFileAloneChangesNothing) {
    open_long(false);
    fail_on_a_full_disk();
    ASSERT_EQ(read_file(real_), text_);
    EXPECT_FALSE(list_.find(id_)->modified);
    gtk_text_buffer_insert_at_cursor(buffer(), "x", -1);
    EXPECT_TRUE(list_.find(id_)->modified);
    gtk_text_buffer_undo(buffer());
    EXPECT_FALSE(list_.find(id_)->modified);
}

TEST_F(SaveFailureTest, AFailedSaveUnderAnotherNameLeavesTheDocumentAsItWas) {
    open_long(false);
    std::optional<bool> saved;
    {
        const FullDisk full(8192);
        saves_->save_to(id_, folder_ + "/other.txt", [&saved](bool ok) { saved = ok; });
        ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    }
    EXPECT_FALSE(*saved);
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_EQ(list_.find(id_)->path, real_);
}

TEST_F(SaveFailureTest, AFailedSaveGivesAQuitUp) {
    bool quit = false;
    {
        const FullDisk full(1);
        saves_->save(id_);
        saves_->ask_before_quit([&quit] { quit = true; });
        ASSERT_TRUE(pump_until([this] { return !errors_.empty(); }));
    }
    spin(kShortLimitMs + 200);
    EXPECT_FALSE(quit);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
}

// GtkSourceView would write other bytes in its place (LB-23).
TEST_F(SaveFailureTest, ATextWithAParagraphSeparatorIsNotWritten) {
    gtk_text_buffer_set_text(buffer(), "a\u2029b\n", -1);
    EXPECT_FALSE(save_and_wait());
    EXPECT_EQ(read_file(path_), "one\n");
    EXPECT_TRUE(list_.find(id_)->modified);
    ASSERT_EQ(errors_.size(), 1u);
    EXPECT_NE(errors_[0].find(vermilion::paragraph_separator_reason()), std::string::npos);
    gtk_text_buffer_set_text(buffer(), "a\nb\n", -1);
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), "a\nb\n");
}

TEST_F(SaveFailureTest, AGoodSaveStaysGoodPastTheLimit) {
    *go_ = true;
    answer_slowly(100, go_);
    ASSERT_TRUE(save_and_wait());
    spin(300);
    EXPECT_FALSE(list_.find(id_)->modified);
    EXPECT_EQ(tabs_->editor(id_)->read_back(), EditorPage::ReadBack::Same);
    EXPECT_EQ(messages_.back(), vermilion::saved_message("a.txt"));
}

TEST_F(SaveFailureTest, TheBarGoesWithALateRightAnswer) {
    save_wrong_with_the_bar();
    answer_slowly(50, go_);
    EXPECT_FALSE(save_and_wait());
    EXPECT_TRUE(tabs_->editor(id_)->banner_visible());
    *go_ = true;
    ASSERT_TRUE(pump_until([this] { return !list_.find(id_)->modified; }));
    EXPECT_FALSE(tabs_->editor(id_)->banner_visible());
}

// The file was deleted, and the save that writes it again is answered late: right, it is no longer
// gone; wrong, the bar is the one whose Reload asks first.
TEST_F(SaveFailureTest, ADeletedFileSavedAgainIsNoLongerGoneAfterALateAnswer) {
    watch();
    fs::remove(path_);
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return list_.find(id_)->deleted_on_disk; }));
    answer_slowly(50, go_);
    EXPECT_FALSE(save_and_wait());
    EXPECT_TRUE(list_.find(id_)->needs_save());
    *go_ = true;
    ASSERT_TRUE(pump_until([this] { return !list_.find(id_)->modified; }));
    EXPECT_FALSE(list_.find(id_)->needs_save());
}

TEST_F(SaveFailureTest, ADeletedFileFoundWrongLateHasTheBarThatAsks) {
    watch();
    fs::remove(path_);
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return list_.find(id_)->deleted_on_disk; }));
    tabs_->editor(id_)->set_saved_checker(
        [go = go_](const std::string& path, const std::string& text,
                   const vermilion::TextFormat& format) {
            while (!*go) {
                g_usleep(1000);
            }
            write_file(path, "wrong\n");
            return vermilion::check_saved_file(path, text, format);
        },
        50);
    EXPECT_FALSE(save_and_wait());
    *go_ = true;
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->banner_visible(); }));
    EXPECT_EQ(tabs_->editor(id_)->banner_text(),
              vermilion::banner_text(BannerKind::NotAsSaved, "a.txt"));
    EXPECT_FALSE(list_.find(id_)->deleted_on_disk);
    EXPECT_TRUE(list_.find(id_)->modified);
}

// The same for an answer in time.
TEST_F(SaveFailureTest, ADeletedFileSavedAgainWrongIsNoLongerGone) {
    watch();
    fs::remove(path_);
    external_->check(id_);
    ASSERT_TRUE(pump_until([this] { return list_.find(id_)->deleted_on_disk; }));
    keep_wrong();
    EXPECT_FALSE(save_and_wait());
    EXPECT_FALSE(list_.find(id_)->deleted_on_disk);
}

// The file has the format of the save, so a format chosen since is not in it.
TEST_F(SaveFailureTest, AFormatChosenAfterTheLimitIsAnEdit) {
    answer_slowly(50, go_);
    EXPECT_FALSE(save_and_wait());
    formats().set_line_ending(id_, "crlf");
    *go_ = true;
    ASSERT_TRUE(pump_until(
        [this] { return tabs_->editor(id_)->read_back() == EditorPage::ReadBack::Same; }));
    spin(50);
    EXPECT_TRUE(list_.find(id_)->modified);
    EXPECT_TRUE(save_and_wait());
    EXPECT_EQ(read_file(path_), "two\r\none\r\n");
}

TEST_F(SaveFailureTest, AFormatChosenBeforeTheEndingIsKept) {
    keep_right();
    saves_->save(id_);
    while (tabs_->editor(id_)->saving()) {
        g_main_context_iteration(nullptr, TRUE);
    }
    formats().set_line_ending(id_, "crlf");
    spin(200);
    EXPECT_EQ(list_.find(id_)->format.line_ending, vermilion::LineEnding::CrLf);
    EXPECT_TRUE(list_.find(id_)->modified);
}

// The document had no edits before its save, so only the save tells that something may be lost.
TEST_F(SaveFailureTest, AQuitAsksAboutADocumentWhoseSaveHasNotEnded) {
    keep_right();
    ASSERT_TRUE(save_and_wait());
    answer_slowly(5000, go_);
    bool quit = false;
    saves_->save(id_);
    ASSERT_FALSE(list_.find(id_)->modified);
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Close Without Saving");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    *go_ = true;
}

TEST_F(SaveFailureTest, WhatIsTypedWhileTheFileIsReadBackShowsAtOnce) {
    keep_right();
    ASSERT_TRUE(save_and_wait());
    answer_slowly(5000, go_);
    saves_->save(id_);
    ASSERT_TRUE(pump_until([this] {
        return gtk_text_view_get_editable(GTK_TEXT_VIEW(tabs_->editor(id_)->view())) != FALSE;
    }));
    EXPECT_FALSE(list_.find(id_)->modified);
    gtk_text_buffer_insert_at_cursor(buffer(), "typed ", -1);
    EXPECT_TRUE(tabs_->editor(id_)->saving());
    EXPECT_TRUE(list_.find(id_)->modified);
    // Taken back before the answer: the document is the file's again once that has come.
    gtk_text_buffer_undo(buffer());
    *go_ = true;
    EXPECT_TRUE(pump_until([this] { return !list_.find(id_)->modified; }));
}

TEST_F(SaveFailureTest, AQuitWaitsForEverySave) {
    const DocumentId one = id_;
    answer_slowly(5000, go_);
    path_ = folder_ + "/two.txt";
    write_file(path_, "2\n");
    open();
    const auto go_two = std::make_shared<std::atomic<bool>>(false);
    answer_slowly(5000, go_two);
    bool quit = false;
    saves_->save(one);
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    spin(100);
    *go_ = true;
    spin(150);
    EXPECT_FALSE(quit);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    *go_two = true;
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
}

// Each quit waits its own time.
TEST_F(SaveFailureTest, ASecondQuitWaitsAgain) {
    answer_slowly(5000, go_);
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Cancel");
    spin(50); // the answer comes from the main loop
    saves_->ask_before_quit([&quit] { quit = true; });
    spin(200);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    *go_ = true;
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
}

// The save that the quit's own question started never ends, here because its answer never comes.
// The next quit is not refused: it waits, and asks again.
TEST_F(SaveFailureTest, AQuitWhoseOwnSaveHangsCanBeAskedForAgain) {
    answer_slowly(5000, go_);
    int quits = 0;
    saves_->ask_before_quit([&quits] { ++quits; });
    press("Save");
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->saving(); }));
    spin(kShortLimitMs + 200);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    saves_->ask_before_quit([&quits] { ++quits; });
    press("Close Without Saving");
    ASSERT_TRUE(pump_until([&quits] { return quits > 0; }));
    *go_ = true;
    spin(200);
    EXPECT_EQ(quits, 1);
}

// The same, but the save ends well while the second quit waits: that one goes on, once.
TEST_F(SaveFailureTest, AQuitAskedForAgainGoesOnWhenItsSaveEnds) {
    answer_slowly(5000, go_);
    int quits = 0;
    saves_->ask_before_quit([&quits] { ++quits; });
    press("Save");
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->saving(); }));
    saves_->ask_before_quit([&quits] { ++quits; });
    spin(100);
    EXPECT_EQ(quits, 0);
    *go_ = true;
    EXPECT_TRUE(pump_until([&quits] { return quits > 0; }));
    spin(200);
    EXPECT_EQ(quits, 1);
}

// While the person reads "Save Anyway?", the time that a quit waits for saves stands still.
TEST_F(SaveFailureTest, AQuitAsksNothingWhileSaveAnywayIsOpen) {
    write_file(path_, "somebody else\n");
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    ASSERT_TRUE(pump_until([] { return question_button("Save Anyway") != nullptr; }));
    spin(kShortLimitMs + 300);
    EXPECT_NE(question_button("Save Anyway"), nullptr);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    press("Save Anyway");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    EXPECT_EQ(read_file(path_), "two\none\n");
}

// The save that Save Anyway starts has the time that any save has.
TEST_F(SaveFailureTest, ASaveAnywayThatDoesNotEndCannotStopAQuit) {
    write_file(path_, "somebody else\n");
    answer_slowly(5000, go_);
    bool quit = false;
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    press("Save Anyway");
    press("Close Without Saving");
    EXPECT_TRUE(pump_until([&quit] { return quit; }));
    *go_ = true;
}

// Another document's save that ends well meanwhile does not let the quit go on either.
TEST_F(SaveFailureTest, AGoodSaveMeanwhileDoesNotAnswerSaveAnyway) {
    const DocumentId one = id_;
    answer_slowly(5000, go_);
    path_ = folder_ + "/two.txt";
    write_file(path_, "2\n");
    open();
    write_file(path_, "somebody else\n");
    bool quit = false;
    saves_->save(one);
    saves_->save(id_);
    saves_->ask_before_quit([&quit] { quit = true; });
    ASSERT_TRUE(pump_until([] { return question_button("Save Anyway") != nullptr; }));
    *go_ = true;
    spin(300);
    EXPECT_FALSE(quit);
    EXPECT_EQ(question_button("Close Without Saving"), nullptr);
    press("Cancel");
    spin(100);
    EXPECT_FALSE(quit);
}

// A name that a save is giving to one document is taken, before that save has ended.
TEST_F(SaveFailureTest, TwoDocumentsCannotTakeOneName) {
    answer_slowly(5000, go_);
    const std::string other = folder_ + "/b.txt";
    std::optional<bool> first;
    std::optional<bool> second;
    saves_->save_to(id_, other, [&first](bool ok) { first = ok; });
    ASSERT_TRUE(pump_until([&other] { return fs::exists(other); }));
    tabs_->add_untitled();
    const DocumentId two = *list_.active();
    gtk_text_buffer_insert_at_cursor(GTK_TEXT_BUFFER(tabs_->editor(two)->buffer()), "2", -1);
    saves_->save_to(two, other, [&second](bool ok) { second = ok; });
    ASSERT_TRUE(pump_until([&second] { return second.has_value(); }));
    EXPECT_FALSE(*second);
    EXPECT_EQ(errors_.size(), 1u);
    *go_ = true;
    ASSERT_TRUE(pump_until([&first] { return first.has_value(); }));
    EXPECT_TRUE(*first);
    EXPECT_EQ(read_file(other), "two\none\n");
}

// A reload replaces the text, so what a save left behind is about nothing any more: a late answer
// is dropped, and Undo reaches a clean text again.
TEST_F(SaveFailureTest, AReloadForgetsTheSaveBefore) {
    watch();
    answer_slowly(50, go_);
    EXPECT_FALSE(save_and_wait());
    write_file(path_, "the file's\n");
    external_->reload_from_disk(id_);
    press("Discard and Reload");
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->text() == "the file's\n"; }));
    ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->quiet(); }));
    gtk_text_buffer_insert_at_cursor(buffer(), "x", -1);
    EXPECT_TRUE(list_.find(id_)->modified);
    *go_ = true;
    spin(200);
    EXPECT_EQ(tabs_->editor(id_)->read_back(), EditorPage::ReadBack::None);
    EXPECT_TRUE(list_.find(id_)->modified);
    gtk_text_buffer_undo(buffer());
    EXPECT_FALSE(list_.find(id_)->modified);
}

} // namespace
