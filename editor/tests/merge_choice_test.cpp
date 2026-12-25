// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the places that a merge leaves open in a document: the bar that tells of them, the
// choices, what an edit and an Undo do to them, and the question before a save. On a real display.

#include <gtest/gtest.h>

#include <string>

#include "merge_choice_test_util.h"

using namespace merge_test; // NOLINT: the names of the fixture

namespace {

using vermilion::undecided_text;

class MergePlacesTest : public MergeChoiceTest {
protected:
    // Lines 2 and 8 changed by both, line 5 by the file alone.
    void two_places() {
        type_over(1, "mine");
        type_over(7, "mine too");
        others_write("1\ntheirs\n3\n4\nfive\n6\n7\ntheirs too\n9\n");
        merge();
        ASSERT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\nmine too\n9\n");
        ASSERT_EQ(page()->undecided(), 2u);
    }
    std::string first_text() const { return "1\nmine\n3\n4\nfive\n6\n7\nmine too\n9\n"; }
};

TEST_F(MergePlacesTest, TheBarTellsOfThemAndFollowsTheChoices) {
    two_places();
    EXPECT_EQ(bar(), undecided_text("a.txt", 2, false));
    EXPECT_EQ(merge_button(), nullptr);
    ASSERT_EQ(compare().layout.changes.size(), 2u);
    EXPECT_EQ(report_.layout.changes[0].place, 0u);
    EXPECT_EQ(report_.message, "Undecided 1 of 2: line 2 on disk, line 2 in the editor");
    ASSERT_TRUE(choose(0, DiffChoice::UseLeft));
    EXPECT_EQ(text(), "1\ntheirs\n3\n4\nfive\n6\n7\nmine too\n9\n");
    EXPECT_EQ(bar(), undecided_text("a.txt", 1, true));
    ASSERT_EQ(compare().layout.changes.size(), 1u);
    ASSERT_TRUE(choose(0, DiffChoice::UseBoth));
    EXPECT_EQ(text(), "1\ntheirs\n3\n4\nfive\n6\n7\nmine too\ntheirs too\n9\n");
    EXPECT_EQ(bar(), "");
    EXPECT_EQ(page()->undecided(), 0u);
}

// Merge had the keyboard, and is not in the bar that comes.
TEST_F(MergePlacesTest, TheKeyboardGoesBackToTheText) {
    gtk_window_set_child(parent_, tabs_->widget());
    gtk_window_present(parent_);
    type_over(1, "mine");
    others_write("1\ntheirs\n3\n4\n5\n6\n7\n8\n9\n");
    ASSERT_TRUE(pump_until([this] { return gtk_widget_get_mapped(merge_button()) != FALSE; }));
    gtk_widget_grab_focus(merge_button());
    merge();
    ASSERT_EQ(bar(), undecided_text("a.txt", 1, false));
    EXPECT_EQ(gtk_window_get_focus(parent_), page()->view());
    // Somebody who goes through the bar with Tab stays in it when the file is looked at again.
    GtkWidget* keep = button_in(page()->widget(), "Keep mine");
    gtk_widget_grab_focus(keep);
    external_->check(id_);
    settle();
    EXPECT_EQ(gtk_window_get_focus(parent_), keep);
    gtk_window_set_child(parent_, nullptr);
}

TEST_F(MergePlacesTest, KeepMineDecidesAPlaceAndChangesNothing) {
    two_places();
    compare();
    ASSERT_TRUE(choose(1, DiffChoice::KeepMine));
    EXPECT_EQ(text(), first_text());
    EXPECT_EQ(bar(), undecided_text("a.txt", 1, true));
    // It is a change like any other now.
    ASSERT_EQ(compare().layout.changes.size(), 2u);
    EXPECT_EQ(report_.layout.changes[0].place, 0u);
    EXPECT_EQ(report_.layout.changes[1].place, kNoPlace);
    ASSERT_TRUE(choose(1, DiffChoice::UseLeft)); // and can still be taken from the file
    EXPECT_EQ(text(), "1\nmine\n3\n4\nfive\n6\n7\ntheirs too\n9\n");
    EXPECT_EQ(page()->undecided(), 1u);
}

TEST_F(MergePlacesTest, KeepMineOfTheBarDecidesThemAll) {
    two_places();
    g_signal_emit_by_name(button_in(page()->widget(), "Keep mine"), "clicked");
    EXPECT_EQ(bar(), "");
    EXPECT_EQ(page()->undecided(), 0u);
    EXPECT_TRUE(save_and_wait()); // without a question
    EXPECT_EQ(read_file(path_), first_text());
}

TEST_F(MergePlacesTest, EveryChoiceCanBeTakenBack) {
    two_places();
    compare();
    ASSERT_TRUE(choose(0, DiffChoice::UseBoth));
    const std::string both = text();
    compare();
    ASSERT_TRUE(choose(1, DiffChoice::KeepMine));
    ASSERT_EQ(page()->undecided(), 0u);
    ASSERT_TRUE(take_back());
    EXPECT_EQ(text(), both);
    EXPECT_EQ(bar(), undecided_text("a.txt", 1, true));
    ASSERT_TRUE(take_back());
    EXPECT_EQ(text(), first_text());
    EXPECT_EQ(page()->undecided(), 2u);
    ASSERT_EQ(compare().layout.changes.size(), 2u);
    EXPECT_EQ(report_.layout.changes[0].place, 0u);
    EXPECT_EQ(report_.layout.changes[0].b_begin, 1u);
    EXPECT_EQ(report_.layout.changes[1].place, 1u);
    EXPECT_FALSE(take_back()); // there is none
    EXPECT_EQ(text(), first_text());
}

// Each keeps all the places as they were: in a long file with many of them that adds up.
TEST_F(MergePlacesTest, TheLastHundredCanBeTakenBack) {
    const std::string line = "one line\n";
    for (int i = 0; i < 103; ++i) {
        vermilion::ui::EditorPage::Choice choice;
        choice.edits = page()->edits();
        choice.edit = vermilion::TextEdit{0, 0, line};
        ASSERT_TRUE(page()->choose(choice));
    }
    int taken = 0;
    while (page()->take_back()) {
        ++taken;
    }
    EXPECT_EQ(taken, 100);
    EXPECT_EQ(text(), line + line + line + kBase);
}

TEST_F(MergePlacesTest, AChoiceForAnotherTextIsNotMade) {
    two_places();
    compare();
    type_over(0, "one line more\n1");
    EXPECT_FALSE(choose(0, DiffChoice::UseLeft));
    EXPECT_EQ(text(), "one line more\n" + first_text());
    EXPECT_EQ(page()->undecided(), 2u);
    // And after typing nothing is taken back: the edit would be lost with it.
    compare();
    ASSERT_TRUE(choose(0, DiffChoice::UseLeft));
    type_over(4, "typed");
    const std::string typed = text();
    EXPECT_FALSE(take_back());
    EXPECT_EQ(text(), typed);
}

TEST_F(MergePlacesTest, TheyGoWithTheirLinesWhileTheTextIsEdited) {
    two_places();
    type_over(0, "0\n1");
    type_over(6, "5\nand more");
    ASSERT_EQ(page()->undecided(), 2u);
    ASSERT_EQ(compare().layout.changes.size(), 4u);
    EXPECT_EQ(report_.layout.changes[1].place, 0u);
    EXPECT_EQ(report_.layout.changes[1].b_begin, 2u);
    EXPECT_EQ(report_.layout.changes[3].place, 1u);
    ASSERT_TRUE(choose(3, DiffChoice::UseLeft));
    ASSERT_TRUE((compare(), choose(1, DiffChoice::UseLeft)));
    EXPECT_EQ(page()->undecided(), 0u);
    EXPECT_NE(text().find("\ntheirs\n3\n"), std::string::npos);
    EXPECT_NE(text().find("\n7\ntheirs too\n9\n"), std::string::npos);
}

// A line that a choice puts right above a place, or right below it, does not belong to it.
TEST_F(MergePlacesTest, TheyStayApartFromALineThatAChoicePutsBesideThem) {
    two_places();
    GtkTextIter begin;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_line(buffer(), &begin, 0);
    gtk_text_buffer_get_iter_at_line(buffer(), &end, 1);
    gtk_text_buffer_delete(buffer(), &begin, &end); // "1", above the first place
    gtk_text_buffer_get_iter_at_line(buffer(), &begin, 1);
    gtk_text_buffer_get_iter_at_line(buffer(), &end, 2);
    gtk_text_buffer_delete(buffer(), &begin, &end); // "3", below it
    ASSERT_EQ(text(), "mine\n4\nfive\n6\n7\nmine too\n9\n");
    ASSERT_EQ(compare().layout.changes.size(), 4u);
    EXPECT_EQ(report_.layout.changes[1].place, 0u);
    ASSERT_TRUE(choose(0, DiffChoice::UseLeft));
    compare();
    ASSERT_TRUE(choose(1, DiffChoice::UseLeft));
    EXPECT_EQ(text(), first_text());
    ASSERT_EQ(compare().layout.changes.size(), 2u);
    EXPECT_EQ(report_.layout.changes[0].b_begin, 1u);
    EXPECT_EQ(report_.layout.changes[0].b_end, 2u);
    ASSERT_TRUE(choose(0, DiffChoice::UseLeft));
    EXPECT_EQ(text(), "1\ntheirs\n3\n4\nfive\n6\n7\nmine too\n9\n");
}

// Typing the file's own words there is a decision too.
TEST_F(MergePlacesTest, APlaceThatHoldsTheFilesLinesIsDecided) {
    two_places();
    type_over(1, "theirs");
    EXPECT_EQ(page()->undecided(), 1u);
}

// The text comes back with the Undo, and with it the question: what the page knew of the file
// before the merge counts again.
TEST_F(MergePlacesTest, AnUndoOfAChoiceBringsTheQuestionBack) {
    two_places();
    compare();
    choose(0, DiffChoice::UseLeft);
    compare();
    choose(0, DiffChoice::UseLeft);
    ASSERT_EQ(page()->undecided(), 0u);
    gtk_text_buffer_undo(buffer());
    EXPECT_EQ(text(), "1\ntheirs\n3\n4\nfive\n6\n7\nmine too\n9\n");
    expect_a_question("after the Undo");
    // Merged again, only that place is open.
    merge();
    EXPECT_EQ(page()->undecided(), 1u);
}

TEST_F(MergePlacesTest, ASaveAsksWhileThereAreAny) {
    two_places();
    const std::string disk = read_file(path_);
    std::optional<bool> saved;
    const auto save = [&](const std::string& button) {
        saved.reset();
        saves_->save(id_, [&saved](bool ok) { saved = ok; });
        press(button);
        ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    };
    save("Cancel");
    EXPECT_FALSE(*saved);
    EXPECT_EQ(read_file(path_), disk);
    save("Show Diff");
    EXPECT_FALSE(*saved);
    EXPECT_EQ(shown_, 1);
    EXPECT_EQ(read_file(path_), disk);
    EXPECT_EQ(page()->undecided(), 2u);
    save("Save Anyway");
    EXPECT_TRUE(*saved);
    EXPECT_EQ(read_file(path_), first_text());
    settle();
    EXPECT_EQ(bar(), "");
    EXPECT_EQ(page()->undecided(), 0u);
    EXPECT_FALSE(modified());
}

TEST_F(MergePlacesTest, SaveAsToAnotherFileDoesNotAsk) {
    two_places();
    const std::string other = folder_ + "/b.txt";
    std::optional<bool> saved;
    saves_->save_to(id_, other, [&saved](bool ok) { saved = ok; });
    ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    EXPECT_TRUE(*saved);
    EXPECT_EQ(read_file(other), first_text());
    EXPECT_EQ(read_file(path_), "1\ntheirs\n3\n4\nfive\n6\n7\ntheirs too\n9\n");
    EXPECT_EQ(page()->undecided(), 0u); // they were about the other file
}

TEST_F(MergePlacesTest, SaveAsToItsOwnFileAsks) {
    two_places();
    saves_->save_to(id_, path_);
    press("Cancel");
    EXPECT_EQ(read_file(path_), "1\ntheirs\n3\n4\nfive\n6\n7\ntheirs too\n9\n");
}

// One question, not two: the one before the tab closes tells of the places.
TEST_F(MergePlacesTest, ClosingTheTabAsksOnce) {
    two_places();
    saves_->request_close(id_);
    press("Save");
    ASSERT_TRUE(pump_until([this] { return list_.find(id_) == nullptr; }));
    EXPECT_EQ(read_file(path_), first_text());
}

// The file changes once more while the places are open: they stay, for its new lines.
TEST_F(MergePlacesTest, AnotherMergeCarriesThemOn) {
    two_places();
    others_write("0\n1\ntheirs\n3\n4\nfive\n6\n7\nnewer\n9\n");
    EXPECT_NE(merge_button(), nullptr); // the bar of a changed file is there again
    merge();
    EXPECT_EQ(text(), "0\n" + first_text());
    EXPECT_EQ(page()->undecided(), 2u);
    ASSERT_EQ(compare().layout.changes.size(), 2u);
    EXPECT_EQ(report_.layout.changes[0].place, 0u);
    ASSERT_TRUE(choose(1, DiffChoice::UseLeft));
    EXPECT_EQ(text(), "0\n1\nmine\n3\n4\nfive\n6\n7\nnewer\n9\n");
}

// Reload takes the file whole, and Keep mine of the changed bar the text whole.
TEST_F(MergePlacesTest, TheyEndWithTheFilesVersionTheyAreAbout) {
    two_places();
    others_write("1\ntheirs\n3\n4\nfive\n6\n7\nnewer\n9\n");
    g_signal_emit_by_name(button_in(page()->widget(), "Keep mine"), "clicked");
    settle();
    EXPECT_EQ(page()->undecided(), 0u);
    ASSERT_EQ(compare().layout.changes.size(), 2u);
    EXPECT_EQ(report_.layout.changes[0].place, kNoPlace);
}

// Compared with the clipboard, a selection is all that a choice can change.
TEST_F(MergePlacesTest, AChoiceInASelectionLeavesTheRestAlone) {
    GtkTextIter begin;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_line(buffer(), &begin, 2);
    gtk_text_buffer_get_iter_at_line(buffer(), &end, 5);
    gtk_text_buffer_select_range(buffer(), &begin, &end);
    auto passage = std::make_shared<vermilion::ui::TextPassage>(buffer());
    ASSERT_EQ(passage->text(), "3\n4\n5\n");
    auto target =
        std::make_shared<vermilion::ui::CompareTarget>(*tabs_, id_, passage, [](DocumentId) {});
    vermilion::ui::DiffLauncher::Request request;
    target->join(request, std::string(), std::nullopt);
    vermilion::DiffRequest sides;
    target->taken(sides, false);
    vermilion::ui::DiffLauncher::Made made;
    made.change.a_end = 1;
    made.change.b_begin = 1;
    made.change.b_end = 2;
    made.edit = vermilion::MergeEdit{1, 2, "four\nand more\n"};
    ASSERT_TRUE(request.target.choose(made));
    EXPECT_EQ(text(), "1\n2\n3\nfour\nand more\n5\n6\n7\n8\n9\n");
    EXPECT_EQ(passage->text(), "3\nfour\nand more\n5\n");
    ASSERT_TRUE(request.target.take_back());
    EXPECT_EQ(text(), kBase);
}

TEST_F(MergePlacesTest, NothingIsChosenInAReadOnlyDocument) {
    two_places();
    compare();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(page()->view()), FALSE);
    EXPECT_FALSE(request_.target.can_change());
    EXPECT_FALSE(choose(0, DiffChoice::UseLeft));
    EXPECT_EQ(text(), first_text());
}

} // namespace
