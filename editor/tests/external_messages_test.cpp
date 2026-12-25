// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the texts shown when a file changes on disk.

#include <gtest/gtest.h>

#include <string>

#include "core/external_change.h"
#include "core/external_messages.h"
#include "core/save_messages.h"

namespace {

using vermilion::banner_buttons;
using vermilion::banner_text;
using vermilion::BannerButtons;
using vermilion::BannerKind;
using vermilion::close_question;
using vermilion::close_question_for;
using vermilion::CloseCase;
using vermilion::deleted_message;
using vermilion::quit_changed_line;
using vermilion::reloaded_encoding_message;
using vermilion::reloaded_message;

TEST(ExternalMessages, ReloadedStatusLine) {
    EXPECT_EQ(reloaded_message("notes.txt"),
              std::string("Reloaded \u201cnotes.txt\u201d (changed on disk)"));
}

TEST(ExternalMessages, ReloadedWithAnotherEncodingStatusLine) {
    EXPECT_EQ(reloaded_encoding_message("notes.txt", "Windows-1252"),
              std::string("Reloaded \u201cnotes.txt\u201d (changed on disk); the encoding is now "
                          "Windows-1252"));
}

TEST(ExternalMessages, DeletedStatusLine) {
    EXPECT_EQ(deleted_message("notes.txt"),
              std::string("\u201cnotes.txt\u201d was deleted or moved on disk"));
}

TEST(ExternalMessages, ChangedBannerText) {
    EXPECT_EQ(banner_text(BannerKind::Changed, "a.cpp"),
              std::string("\u201ca.cpp\u201d changed on disk."));
}

TEST(ExternalMessages, ChangedLargeBannerText) {
    EXPECT_EQ(banner_text(BannerKind::ChangedLarge, "big.log"),
              std::string("\u201cbig.log\u201d changed on disk. It is large, so it was not "
                          "reloaded."));
}

TEST(ExternalMessages, ReturnedBannerText) {
    EXPECT_EQ(banner_text(BannerKind::Returned, "a.cpp"),
              std::string("\u201ca.cpp\u201d is back on disk after it was deleted or moved."));
}

TEST(ExternalMessages, NotAsSavedBannerText) {
    EXPECT_EQ(banner_text(BannerKind::NotAsSaved, "a.cpp"),
              std::string("\u201ca.cpp\u201d was saved, but the file holds something else."));
}

TEST(ExternalMessages, NoBannerHasNoText) {
    EXPECT_TRUE(banner_text(BannerKind::None, "a.cpp").empty());
}

TEST(ExternalMessages, ChangedButtons) {
    const BannerButtons buttons = banner_buttons(BannerKind::Changed);
    EXPECT_EQ(buttons.reload, "Reload");
    EXPECT_EQ(buttons.secondary, "Keep mine");
    EXPECT_EQ(buttons.diff, "Show diff");
}

TEST(ExternalMessages, ReturnedButtonsAreTheChangedButtons) {
    const BannerButtons buttons = banner_buttons(BannerKind::Returned);
    EXPECT_EQ(buttons.reload, "Reload");
    EXPECT_EQ(buttons.secondary, "Keep mine");
    EXPECT_EQ(buttons.diff, "Show diff");
}

TEST(ExternalMessages, ChangedLargeButtons) {
    const BannerButtons buttons = banner_buttons(BannerKind::ChangedLarge);
    EXPECT_EQ(buttons.reload, "Reload");
    EXPECT_EQ(buttons.secondary, "Ignore");
    EXPECT_TRUE(buttons.diff.empty());
}

TEST(ExternalMessages, NotAsSavedButtons) {
    const BannerButtons buttons = banner_buttons(BannerKind::NotAsSaved);
    EXPECT_EQ(buttons.save, "Save Again");
    EXPECT_EQ(buttons.reload, "Reload");
    EXPECT_TRUE(buttons.secondary.empty());
    EXPECT_EQ(buttons.diff, "Show diff");
    EXPECT_TRUE(banner_buttons(BannerKind::Changed).save.empty());
}

TEST(ExternalMessages, NotReadBackStatusLine) {
    EXPECT_EQ(vermilion::not_read_back_message("a.cpp"),
              std::string("\u201ca.cpp\u201d was saved, but the file could not be read back."));
}

TEST(ExternalMessages, NoBannerHasNoButtons) {
    const BannerButtons buttons = banner_buttons(BannerKind::None);
    EXPECT_TRUE(buttons.reload.empty());
    EXPECT_TRUE(buttons.secondary.empty());
    EXPECT_TRUE(buttons.diff.empty());
}

TEST(ExternalMessages, QuitLine) {
    EXPECT_EQ(quit_changed_line(), std::string("This file also changed on disk."));
}

TEST(ExternalMessages, TheUsualCloseQuestionIsTheSaveMessagesOne) {
    const vermilion::OpenQuestion usual = close_question("notes.txt");
    const vermilion::OpenQuestion question = close_question_for("notes.txt", CloseCase::Edited);
    EXPECT_EQ(question.message, usual.message);
    EXPECT_EQ(question.detail, usual.detail);
}

TEST(ExternalMessages, AChangedFileAddsOneLineToTheDetail) {
    const vermilion::OpenQuestion usual = close_question("notes.txt");
    const vermilion::OpenQuestion question =
        close_question_for("notes.txt", CloseCase::EditedFileChanged);
    EXPECT_EQ(question.message, usual.message);
    EXPECT_EQ(question.detail,
              std::string("If you don't save, your changes will be lost.\nThis file also changed "
                          "on disk."));
}

TEST(ExternalMessages, AGoneFileGetsItsOwnQuestion) {
    const vermilion::OpenQuestion question = close_question_for("notes.txt", CloseCase::FileGone);
    EXPECT_EQ(question.message, std::string("Save \u201cnotes.txt\u201d before closing?"));
    EXPECT_EQ(question.detail,
              std::string("The file was deleted or moved on disk. If you don't save, its text "
                          "will be lost."));
}

TEST(MergeMessages, TheyCountWhatWasTakenAndWhatStayed) {
    using vermilion::merged_message;
    EXPECT_EQ(merged_message("a.txt", 3, 0),
              "Merged \u201ca.txt\u201d: 3 changes taken from disk.");
    EXPECT_EQ(merged_message("a.txt", 1, 1),
              "Merged \u201ca.txt\u201d: 1 change taken from disk; your lines kept in 1 place.");
    EXPECT_EQ(merged_message("a.txt", 0, 2),
              "Merged \u201ca.txt\u201d: nothing taken from disk; your lines kept in 2 places.");
    EXPECT_EQ(merged_message("a.txt", 0, 0),
              "\u201ca.txt\u201d already holds every change made on disk.");
    EXPECT_EQ(vermilion::merge_failed_message("a.txt", "The file cannot be read."),
              "Could not merge \u201ca.txt\u201d. The file cannot be read.");
}

TEST(MergeMessages, TheyCountWhatIsStillToDecide) {
    using vermilion::undecided_text;
    EXPECT_EQ(undecided_text("a.txt", 2, false),
              "\u201ca.txt\u201d was merged. In 2 places you and the file changed the same lines.");
    EXPECT_EQ(undecided_text("a.txt", 1, false),
              "\u201ca.txt\u201d was merged. In 1 place you and the file changed the same lines.");
    EXPECT_EQ(undecided_text("a.txt", 2, true),
              "\u201ca.txt\u201d was merged. 2 places are still undecided.");
    EXPECT_EQ(undecided_text("a.txt", 1, true),
              "\u201ca.txt\u201d was merged. One place is still undecided.");
}

TEST(MergeMessages, TheQuestionBeforeASaveSaysWhatIsLost) {
    vermilion::OpenQuestion question = vermilion::undecided_question("a.txt", 2);
    EXPECT_EQ(question.message, "Save \u201ca.txt\u201d with 2 places undecided?");
    EXPECT_EQ(question.detail, "Your lines will replace the file's in these places. The file's "
                               "version will be gone.");
    question = vermilion::undecided_question("a.txt", 1);
    EXPECT_EQ(question.message, "Save \u201ca.txt\u201d with 1 place undecided?");
    EXPECT_EQ(question.detail,
              "Your lines will replace the file's in this place. The file's version will be gone.");
}

TEST(MergeMessages, TheQuestionBeforeAClosingTellsOfThemToo) {
    EXPECT_EQ(close_question_for("a.txt", CloseCase::EditedFileChanged, 1).detail,
              close_question_for("a.txt", CloseCase::EditedFileChanged).detail +
                  "\n1 place of a merge is undecided: a save writes your lines there.");
    EXPECT_EQ(close_question_for("a.txt", CloseCase::Edited, 3).detail,
              close_question("a.txt").detail +
                  "\n3 places of a merge are undecided: a save writes your lines there.");
    // Nothing of the file is there to be replaced.
    EXPECT_EQ(close_question_for("a.txt", CloseCase::FileGone, 3).detail,
              close_question_for("a.txt", CloseCase::FileGone).detail);
}

// Only a changed file has it: not one that came back, is large, or does not hold the last save.
TEST(MergeMessages, OnlyTheChangedBannerHasTheButton) {
    EXPECT_EQ(vermilion::banner_buttons(BannerKind::Changed).merge, "Merge");
    EXPECT_EQ(vermilion::banner_buttons(BannerKind::Returned).merge, "");
    EXPECT_EQ(vermilion::banner_buttons(BannerKind::ChangedLarge).merge, "");
    EXPECT_EQ(vermilion::banner_buttons(BannerKind::NotAsSaved).merge, "");
    EXPECT_EQ(vermilion::banner_buttons(BannerKind::NotAsSaved).save, "Save Again");
}

} // namespace
