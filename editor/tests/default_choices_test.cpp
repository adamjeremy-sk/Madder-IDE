// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the user's default programs read from and edited in mimeapps.list text.

#include "core/default_choices.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

namespace {

using vermilion::DefaultChoices;
using vermilion::first_choice;
using vermilion::read_default_choices;
using vermilion::with_default;
using vermilion::without_association;
using vermilion::without_default;
using Ids = std::vector<std::string>;

constexpr char kOwn[] = "io.github.adamjeremy_sk.Vermilion.desktop";

// A mimeapps.list as GIO writes it, with a comment of the user's.
const std::string kFile = "# my own note\n"
                          "[Added Associations]\n"
                          "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;gedit.desktop;\n"
                          "\n"
                          "[Default Applications]\n"
                          "text/plain=io.github.adamjeremy_sk.Vermilion.desktop\n"
                          "text/x-csrc=io.github.adamjeremy_sk.Vermilion.desktop\n"
                          "text/html=firefox.desktop\n";

} // namespace

TEST(DefaultChoicesNames, TheGroupName) {
    EXPECT_STREQ(vermilion::kDefaultApplicationsGroup, "Default Applications");
}

TEST(DefaultChoicesNames, TheAddedAssociationsGroup) {
    EXPECT_STREQ(vermilion::kAddedAssociationsGroup, "Added Associations");
}

TEST(ReadDefaultChoices, ReadsEachTypeAndItsList) {
    const DefaultChoices choices = read_default_choices("[Default Applications]\n"
                                                        "text/plain=gedit.desktop\n"
                                                        "text/x-csrc=a.desktop;b.desktop;\n");
    ASSERT_EQ(choices.size(), 2u);
    EXPECT_EQ(choices.at("text/plain"), (Ids{"gedit.desktop"}));
    EXPECT_EQ(choices.at("text/x-csrc"), (Ids{"a.desktop", "b.desktop"}));
}

TEST(ReadDefaultChoices, DropsEmptyIdsAndTypesLeftWithNone) {
    const DefaultChoices choices = read_default_choices("[Default Applications]\n"
                                                        "text/plain=;a.desktop;;\n"
                                                        "text/x-csrc=\n"
                                                        "text/x-chdr=;\n");
    ASSERT_EQ(choices.size(), 1u);
    EXPECT_EQ(choices.at("text/plain"), (Ids{"a.desktop"}));
}

TEST(ReadDefaultChoices, ReadsOnlyTheDefaultApplications) {
    const DefaultChoices choices = read_default_choices("[Added Associations]\n"
                                                        "text/markdown=a.desktop;\n"
                                                        "[Removed Associations]\n"
                                                        "text/css=b.desktop;\n");
    EXPECT_TRUE(choices.empty());
}

TEST(ReadDefaultChoices, ATypeWhoseValueCannotBeReadIsLeftOut) {
    // "\q" is no key-file escape, so GLib gives no list for text/plain.
    const DefaultChoices choices = read_default_choices("[Default Applications]\n"
                                                        "text/plain=a.desktop\\q\n"
                                                        "text/css=b.desktop\n");
    ASSERT_EQ(choices.size(), 1u);
    EXPECT_EQ(choices.at("text/css"), (Ids{"b.desktop"}));
}

TEST(ReadDefaultChoices, TextThatIsNotAKeyFileGivesNoChoices) {
    EXPECT_TRUE(read_default_choices("this is not [ a key file\ntext/plain=a.desktop\n").empty());
    EXPECT_TRUE(read_default_choices("").empty());
}

TEST(FirstChoice, IsTheFirstIdListedOrEmpty) {
    const DefaultChoices choices = read_default_choices(kFile);
    EXPECT_EQ(first_choice(choices, "text/plain"), kOwn);
    EXPECT_EQ(first_choice(choices, "text/html"), "firefox.desktop");
    EXPECT_EQ(first_choice(choices, "text/css"), "");
    const DefaultChoices two = read_default_choices("[Default Applications]\n"
                                                    "text/plain=a.desktop;b.desktop;\n");
    EXPECT_EQ(first_choice(two, "text/plain"), "a.desktop");
}

TEST(WithoutDefault, TheKeyGoesWhenTheEditorWasTheOnlyChoice) {
    const std::optional<std::string> edited = without_default(kFile, "text/plain", kOwn);
    ASSERT_TRUE(edited.has_value());
    // The key itself goes, not just its list.
    EXPECT_EQ(edited->find("text/plain=\n"), std::string::npos);
    const DefaultChoices choices = read_default_choices(*edited);
    EXPECT_EQ(choices.count("text/plain"), 0u);
    EXPECT_EQ(choices.at("text/x-csrc"), (Ids{kOwn}));
    EXPECT_EQ(choices.at("text/html"), (Ids{"firefox.desktop"}));
}

TEST(WithoutDefault, TheOtherIdsOfTheListStayInTheirOrder) {
    const std::string text = "[Default Applications]\n"
                             "text/plain=a.desktop;io.github.adamjeremy_sk.Vermilion.desktop;b."
                             "desktop;\n";
    const std::optional<std::string> edited = without_default(text, "text/plain", kOwn);
    ASSERT_TRUE(edited.has_value());
    EXPECT_EQ(read_default_choices(*edited).at("text/plain"), (Ids{"a.desktop", "b.desktop"}));
}

TEST(WithoutDefault, EveryCopyOfTheEditorGoes) {
    const std::string text = "[Default Applications]\n"
                             "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;a.desktop;io."
                             "github.adamjeremy_sk.Vermilion.desktop;\n";
    const std::optional<std::string> edited = without_default(text, "text/plain", kOwn);
    ASSERT_TRUE(edited.has_value());
    EXPECT_EQ(read_default_choices(*edited).at("text/plain"), (Ids{"a.desktop"}));
}

TEST(WithoutDefault, CommentsOtherGroupsAndOtherTypesStay) {
    const std::optional<std::string> edited = without_default(kFile, "text/plain", kOwn);
    ASSERT_TRUE(edited.has_value());
    EXPECT_NE(edited->find("# my own note"), std::string::npos);
    EXPECT_NE(edited->find("[Added Associations]\ntext/plain=io.github.adamjeremy_sk.Vermilion."
                           "desktop;gedit.desktop;\n"),
              std::string::npos);
    EXPECT_NE(edited->find("text/x-csrc=io.github.adamjeremy_sk.Vermilion.desktop\n"),
              std::string::npos);
    EXPECT_NE(edited->find("text/html=firefox.desktop\n"), std::string::npos);
}

TEST(WithoutDefault, NothingToTakeOutLeavesTheTextAsItWas) {
    const std::string odd = "# spaces kept\n[Default Applications]\ntext/plain = gedit.desktop\n\n";
    EXPECT_EQ(without_default(odd, "text/plain", kOwn), std::optional<std::string>(odd));
    EXPECT_EQ(without_default(odd, "text/x-csrc", kOwn), std::optional<std::string>(odd));
    const std::string no_group = "[Added Associations]\ntext/plain=" + std::string(kOwn) + ";\n";
    EXPECT_EQ(without_default(no_group, "text/plain", kOwn), std::optional<std::string>(no_group));
    EXPECT_EQ(without_default("", "text/plain", kOwn), std::optional<std::string>(""));
}

TEST(WithoutDefault, AValueThatCannotBeReadIsLeftAlone) {
    const std::string text = "[Default Applications]\n"
                             "text/plain=io.github.adamjeremy_sk.Vermilion.desktop\\q\n";
    EXPECT_EQ(without_default(text, "text/plain", kOwn), std::optional<std::string>(text));
}

TEST(WithoutDefault, OnlyAWholeIdIsTakenOut) {
    const std::string text = "[Default Applications]\n"
                             "text/plain=io.github.adamjeremy_sk.Vermilion.desktop.old;\n";
    EXPECT_EQ(without_default(text, "text/plain", kOwn), std::optional<std::string>(text));
}

TEST(WithoutDefault, TextThatIsNotAKeyFileIsRefused) {
    EXPECT_EQ(without_default("this is not [ a key file\n", "text/plain", kOwn), std::nullopt);
}

TEST(WithoutAssociation, TheEditorLeavesTheAddedListAndTheDefaultStays) {
    const std::optional<std::string> edited = without_association(kFile, "text/plain", kOwn);
    ASSERT_TRUE(edited.has_value());
    EXPECT_EQ(*edited, "# my own note\n"
                       "[Added Associations]\n"
                       "text/plain=gedit.desktop;\n"
                       "\n"
                       "[Default Applications]\n"
                       "text/plain=io.github.adamjeremy_sk.Vermilion.desktop\n"
                       "text/x-csrc=io.github.adamjeremy_sk.Vermilion.desktop\n"
                       "text/html=firefox.desktop\n");
}

TEST(WithoutAssociation, TheKeyGoesWhenTheEditorWasAlone) {
    const std::string text = "[Added Associations]\n"
                             "text/css=io.github.adamjeremy_sk.Vermilion.desktop;\n"
                             "text/x-go=b.desktop;\n";
    EXPECT_EQ(without_association(text, "text/css", kOwn),
              std::optional<std::string>("[Added Associations]\ntext/x-go=b.desktop;\n"));
}

TEST(WithoutAssociation, NothingToTakeOutLeavesTheTextAsItWas) {
    const std::string odd = "[Added Associations]\ntext/plain = gedit.desktop;\n";
    EXPECT_EQ(without_association(odd, "text/plain", kOwn), std::optional<std::string>(odd));
    const std::string only_default =
        "[Default Applications]\ntext/plain=" + std::string(kOwn) + "\n";
    EXPECT_EQ(without_association(only_default, "text/plain", kOwn),
              std::optional<std::string>(only_default));
    EXPECT_EQ(without_association("not [ a key file", "text/plain", kOwn), std::nullopt);
}

TEST(WithDefault, TheOneProgramReplacesTheList) {
    const std::string text =
        "[Default Applications]\n"
        "text/css=a.desktop\n"
        "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;mousepad.desktop;\n";
    EXPECT_EQ(with_default(text, "text/plain", "gedit.desktop"),
              std::optional<std::string>("[Default Applications]\n"
                                         "text/css=a.desktop\n"
                                         "text/plain=gedit.desktop\n"));
    // First in a longer list is not alone: the others go.
    EXPECT_EQ(with_default("[Default Applications]\ntext/plain=gedit.desktop;mousepad.desktop;\n",
                           "text/plain", "gedit.desktop"),
              std::optional<std::string>("[Default Applications]\ntext/plain=gedit.desktop\n"));
}

TEST(WithDefault, TheGroupIsAddedWhenItIsMissing) {
    EXPECT_EQ(with_default("# note\n[Added Associations]\ntext/plain=gedit.desktop;\n",
                           "text/plain", "gedit.desktop"),
              std::optional<std::string>("# note\n"
                                         "[Added Associations]\n"
                                         "text/plain=gedit.desktop;\n"
                                         "\n"
                                         "[Default Applications]\n"
                                         "text/plain=gedit.desktop\n"));
    EXPECT_EQ(with_default("", "text/plain", "gedit.desktop"),
              std::optional<std::string>("[Default Applications]\ntext/plain=gedit.desktop\n"));
}

TEST(WithDefault, AProgramThatIsAlreadyAloneLeavesTheTextAsItWas) {
    const std::string spaced = "[Default Applications]\ntext/plain = gedit.desktop\n";
    EXPECT_EQ(with_default(spaced, "text/plain", "gedit.desktop"),
              std::optional<std::string>(spaced));
    const std::string listed = "[Default Applications]\ntext/plain=gedit.desktop;\n";
    EXPECT_EQ(with_default(listed, "text/plain", "gedit.desktop"),
              std::optional<std::string>(listed));
}

TEST(WithDefault, TextThatIsNotAKeyFileIsRefused) {
    EXPECT_EQ(with_default("this is not [ a key file\n", "text/plain", "gedit.desktop"),
              std::nullopt);
}

TEST(DefaultChoicesNames, TheRemovedAssociationsGroup) {
    EXPECT_STREQ(vermilion::kRemovedAssociationsGroup, "Removed Associations");
}

TEST(WithAssociation, TheProgramGoesAtTheEndOfTheList) {
    const std::string text = "# my own note\n"
                             "[Added Associations]\n"
                             "text/plain=gedit.desktop;mousepad.desktop;\n"
                             "text/css=a.desktop;\n";
    EXPECT_EQ(vermilion::with_association(text, "text/plain", kOwn),
              std::optional<std::string>("# my own note\n"
                                         "[Added Associations]\n"
                                         "text/plain=gedit.desktop;mousepad.desktop;"
                                         "io.github.adamjeremy_sk.Vermilion.desktop;\n"
                                         "text/css=a.desktop;\n"));
}

TEST(WithAssociation, TheKeyAndTheGroupAreAddedWhenMissing) {
    EXPECT_EQ(
        vermilion::with_association("[Added Associations]\ntext/css=a.desktop;\n", "text/plain",
                                    kOwn),
        std::optional<std::string>("[Added Associations]\n"
                                   "text/css=a.desktop;\n"
                                   "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;\n"));
    EXPECT_EQ(
        vermilion::with_association("[Default Applications]\ntext/plain=gedit.desktop\n",
                                    "text/plain", kOwn),
        std::optional<std::string>("[Default Applications]\n"
                                   "text/plain=gedit.desktop\n"
                                   "\n"
                                   "[Added Associations]\n"
                                   "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;\n"));
    EXPECT_EQ(
        vermilion::with_association("", "text/plain", kOwn),
        std::optional<std::string>("[Added Associations]\n"
                                   "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;\n"));
}

TEST(WithAssociation, AProgramAlreadyListedLeavesTheTextAsItWas) {
    const std::string spaced =
        "[Added Associations]\n"
        "text/plain = gedit.desktop;io.github.adamjeremy_sk.Vermilion.desktop;"
        "b.desktop;\n";
    EXPECT_EQ(vermilion::with_association(spaced, "text/plain", kOwn),
              std::optional<std::string>(spaced));
}

TEST(WithAssociation, OnlyAWholeIdCountsAsListed) {
    EXPECT_EQ(
        vermilion::with_association(
            "[Added Associations]\ntext/plain=io.github.adamjeremy_sk.Vermilion.desktop.old;\n",
            "text/plain", kOwn),
        std::optional<std::string>("[Added Associations]\n"
                                   "text/plain=io.github.adamjeremy_sk.Vermilion.desktop.old;"
                                   "io.github.adamjeremy_sk.Vermilion.desktop;\n"));
}

TEST(WithAssociation, AValueThatCannotBeReadIsReplaced) {
    EXPECT_EQ(
        vermilion::with_association("[Added Associations]\ntext/plain=bad\\qescape;\n",
                                    "text/plain", kOwn),
        std::optional<std::string>("[Added Associations]\n"
                                   "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;\n"));
}

TEST(WithAssociation, TextThatIsNotAKeyFileIsRefused) {
    EXPECT_EQ(vermilion::with_association("not [ a key file", "text/plain", kOwn), std::nullopt);
}

TEST(WithoutRemovedAssociation, TheEditorLeavesTheRemovedList) {
    const std::string text = "[Removed Associations]\n"
                             "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;gedit.desktop;\n"
                             "text/css=io.github.adamjeremy_sk.Vermilion.desktop;\n";
    EXPECT_EQ(vermilion::without_removed_association(text, "text/plain", kOwn),
              std::optional<std::string>("[Removed Associations]\n"
                                         "text/plain=gedit.desktop;\n"
                                         "text/css=io.github.adamjeremy_sk.Vermilion.desktop;\n"));
    EXPECT_EQ(vermilion::without_removed_association(text, "text/css", kOwn),
              std::optional<std::string>(
                  "[Removed Associations]\n"
                  "text/plain=io.github.adamjeremy_sk.Vermilion.desktop;gedit.desktop;\n"));
}

TEST(WithoutRemovedAssociation, OnlyTheRemovedListIsTouched) {
    const std::string added = "[Added Associations]\ntext/plain=" + std::string(kOwn) + ";\n";
    EXPECT_EQ(vermilion::without_removed_association(added, "text/plain", kOwn),
              std::optional<std::string>(added));
    EXPECT_EQ(vermilion::without_removed_association("not [ a key file", "text/plain", kOwn),
              std::nullopt);
}

TEST(DesktopMimeappsNames, EachDesktopInOrderAndInLowerCase) {
    EXPECT_EQ(vermilion::desktop_mimeapps_names("ubuntu:GNOME"),
              (Ids{"ubuntu-mimeapps.list", "gnome-mimeapps.list"}));
    EXPECT_EQ(vermilion::desktop_mimeapps_names("XFCE"), (Ids{"xfce-mimeapps.list"}));
    EXPECT_EQ(vermilion::desktop_mimeapps_names("X-Cinnamon"), (Ids{"x-cinnamon-mimeapps.list"}));
}

TEST(DesktopMimeappsNames, EmptyAndUnsafeNamesAreSkipped) {
    EXPECT_EQ(vermilion::desktop_mimeapps_names(""), Ids{});
    EXPECT_EQ(vermilion::desktop_mimeapps_names("::KDE:"), (Ids{"kde-mimeapps.list"}));
    EXPECT_EQ(vermilion::desktop_mimeapps_names("../up:a/b:x y:.:ok_1-2"),
              (Ids{"ok_1-2-mimeapps.list"}));
}
