// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for --make-default and --revert-default without GIO: the types, the record and the plan.

#include "core/make_default.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/last_tabs.h"
#include "core/settings_file.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::DefaultChoices;
using vermilion::kDefaultTypes;
using vermilion::PreviousDefault;
using vermilion::PreviousDefaults;
using vermilion::RevertStep;
using vermilion::SettingsFile;
using Strings = std::vector<std::string>;

constexpr char kOwn[] = "io.github.adamjeremy_sk.Vermilion.desktop";

// The entry the record holds for `type`; a default PreviousDefault when there is none.
PreviousDefault entry_for(const PreviousDefaults& record, const std::string& type) {
    for (const PreviousDefault& entry : record) {
        if (entry.type == type) {
            return entry;
        }
    }
    return PreviousDefault{};
}

// An `installed` that says yes to the IDs in `present` and counts its questions.
struct Installed {
    std::set<std::string> present;
    int asked = 0;

    bool operator()(const std::string& id) {
        ++asked;
        return present.count(id) != 0;
    }
};

RevertStep put_back(const std::string& type, const std::string& id) {
    return RevertStep{type, RevertStep::Action::PutBack, id};
}

RevertStep removal(const std::string& type) {
    return RevertStep{type, RevertStep::Action::Remove, ""};
}

// The fixture's file stands in for state.ini (only its path differs).
using PreviousDefaultsFile = SettingsDir;

} // namespace

TEST(DefaultTypes, AreTheThirtyThreeOfTheDesignInOrder) {
    const Strings expected = {"text/plain",
                              "application/x-zerosize",
                              "text/x-csrc",
                              "text/x-chdr",
                              "text/x-c++src",
                              "text/x-c++hdr",
                              "text/x-python",
                              "text/x-python3",
                              "application/x-shellscript",
                              "text/markdown",
                              "application/json",
                              "application/yaml",
                              "application/toml",
                              "text/x-cmake",
                              "text/x-makefile",
                              "text/x-log",
                              "text/x-patch",
                              "text/x-java",
                              "text/x-csharp",
                              "text/x-go",
                              "text/rust",
                              "text/javascript",
                              "text/css",
                              "application/x-perl",
                              "application/x-ruby",
                              "text/x-lua",
                              "application/x-php",
                              "application/sql",
                              "application/xml",
                              "text/x-meson",
                              "text/x-systemd-unit",
                              "text/x-readme",
                              "text/x-changelog"};
    const Strings actual(kDefaultTypes.begin(), kDefaultTypes.end());
    EXPECT_EQ(actual, expected);
}

TEST(DefaultTypes, EachTypeOnce) {
    const std::set<std::string_view> unique(kDefaultTypes.begin(), kDefaultTypes.end());
    EXPECT_EQ(unique.size(), kDefaultTypes.size());
}

TEST(DefaultTypes, LeaveHtmlSvgCsvAndLaunchersToOtherPrograms) {
    for (std::string_view other : {"text/html", "application/xhtml+xml", "image/svg+xml",
                                   "text/csv", "application/x-desktop"}) {
        for (std::string_view type : kDefaultTypes) {
            EXPECT_NE(type, other);
        }
    }
}

TEST(PreviousDefaultsNames, TheApprovedName) {
    EXPECT_STREQ(vermilion::kStatePreviousDefaults, "previous_defaults");
}

TEST(PreviousDefaultsText, OneLinePerEntryWithoutALineFeedAfterTheLast) {
    const PreviousDefaults record = {{"text/plain", "org.gnome.TextEditor.desktop"},
                                     {"text/x-csrc", ""},
                                     {"text/markdown", "mousepad.desktop"}};
    EXPECT_EQ(vermilion::format_previous_defaults(record),
              "text/plain org.gnome.TextEditor.desktop\ntext/x-csrc\ntext/markdown "
              "mousepad.desktop");
}

TEST(PreviousDefaultsText, NoEntriesGiveAnEmptyText) {
    EXPECT_EQ(vermilion::format_previous_defaults(PreviousDefaults{}), "");
    EXPECT_TRUE(vermilion::parse_previous_defaults("").empty());
}

TEST(PreviousDefaultsText, ParseReadsWhatFormatWrote) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"},
                                     {"application/x-zerosize", ""},
                                     {"text/x-c++src", "org.kde.kate.desktop"}};
    EXPECT_EQ(vermilion::parse_previous_defaults(vermilion::format_previous_defaults(record)),
              record);
}

TEST(PreviousDefaultsText, TheTypeRunsToTheFirstSpace) {
    const PreviousDefaults record =
        vermilion::parse_previous_defaults("text/plain my editor.desktop\ntext/x-csrc \ntext/css");
    EXPECT_EQ(record,
              (PreviousDefaults{
                  {"text/plain", "my editor.desktop"}, {"text/x-csrc", ""}, {"text/css", ""}}));
}

TEST(PreviousDefaultsText, EmptyLinesLeadingSpacesAndRepeatsAreDropped) {
    const PreviousDefaults record = vermilion::parse_previous_defaults(
        "\n text/x-csrc a.desktop\ntext/plain a.desktop\n\ntext/plain b.desktop\ntext/css\n");
    EXPECT_EQ(record, (PreviousDefaults{{"text/plain", "a.desktop"}, {"text/css", ""}}));
}

TEST_F(PreviousDefaultsFile, TheRecordRoundTripsThroughTheFile) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"}, {"text/x-csrc", ""}};
    SettingsFile file(path_);
    file.load();
    vermilion::store_previous_defaults(record, file, "light");
    ASSERT_TRUE(file.save().is_ok());
    EXPECT_TRUE(contains(text(), "previous_defaults=text/plain gedit.desktop\\ntext/x-csrc\n"));
    SettingsFile reader(path_);
    reader.load();
    EXPECT_EQ(vermilion::load_previous_defaults(reader, "light"), record);
    EXPECT_TRUE(vermilion::load_previous_defaults(reader, "ide").empty());
}

TEST_F(PreviousDefaultsFile, TheTabsAndOtherKeysStay) {
    put("[light]\ntabs=file:///t1.txt\nactive=0\nfuture=1\n");
    SettingsFile file(path_);
    file.load();
    vermilion::store_previous_defaults({{"text/plain", "gedit.desktop"}}, file, "light");
    ASSERT_TRUE(file.save().is_ok());
    SettingsFile reader(path_);
    reader.load();
    EXPECT_EQ(vermilion::load_last_tabs(reader, "light").paths, (Strings{"/t1.txt"}));
    EXPECT_EQ(reader.get_int("light", "future", 0), 1);
}

TEST_F(PreviousDefaultsFile, AMissingOrDamagedFileGivesNoRecord) {
    SettingsFile missing(path_);
    missing.load();
    EXPECT_TRUE(vermilion::load_previous_defaults(missing, "light").empty());
    put("this is not [ a key file\nprevious_defaults=text/plain a.desktop\n");
    SettingsFile damaged(path_);
    damaged.load();
    EXPECT_TRUE(vermilion::load_previous_defaults(damaged, "light").empty());
}

TEST(RecordBeforeMakeDefault, OneEntryPerTypeInOrder) {
    const PreviousDefaults record =
        vermilion::record_before_make_default(PreviousDefaults{}, DefaultChoices{}, kOwn);
    ASSERT_EQ(record.size(), kDefaultTypes.size());
    for (std::size_t i = 0; i < record.size(); ++i) {
        EXPECT_EQ(record[i].type, kDefaultTypes[i]);
        EXPECT_EQ(record[i].desktop_id, "");
    }
}

TEST(RecordBeforeMakeDefault, TheUsersFirstChoiceIsRecorded) {
    const DefaultChoices now = {{"text/plain", {"gedit.desktop", "mousepad.desktop"}},
                                {"text/markdown", {"org.gnome.TextEditor.desktop"}}};
    const PreviousDefaults record =
        vermilion::record_before_make_default(PreviousDefaults{}, now, kOwn);
    EXPECT_EQ(entry_for(record, "text/plain").desktop_id, "gedit.desktop");
    EXPECT_EQ(entry_for(record, "text/markdown").desktop_id, "org.gnome.TextEditor.desktop");
    EXPECT_EQ(entry_for(record, "text/x-csrc").desktop_id, "");
}

TEST(RecordBeforeMakeDefault, ASecondRunKeepsTheEarlierRecordWhereTheEditorIsTheChoice) {
    const PreviousDefaults earlier = {{"text/plain", "gedit.desktop"}, {"text/x-csrc", ""}};
    const DefaultChoices now = {
        {"text/plain", {kOwn}}, {"text/x-csrc", {kOwn}}, {"text/css", {kOwn}}};
    const PreviousDefaults record = vermilion::record_before_make_default(earlier, now, kOwn);
    EXPECT_EQ(entry_for(record, "text/plain").desktop_id, "gedit.desktop");
    EXPECT_EQ(entry_for(record, "text/x-csrc").desktop_id, "");
    EXPECT_EQ(entry_for(record, "text/css").desktop_id, "");
}

TEST(RecordBeforeMakeDefault, ANewChoiceSinceTheEarlierRunReplacesItsRecord) {
    const PreviousDefaults earlier = {{"text/plain", "gedit.desktop"}};
    const DefaultChoices now = {{"text/plain", {"mousepad.desktop"}}};
    const PreviousDefaults record = vermilion::record_before_make_default(earlier, now, kOwn);
    EXPECT_EQ(entry_for(record, "text/plain").desktop_id, "mousepad.desktop");
}

TEST(RecordBeforeMakeDefault, TheEditorItselfIsNeverRecorded) {
    const PreviousDefaults earlier = {{"text/plain", kOwn}};
    const DefaultChoices now = {{"text/plain", {kOwn, "gedit.desktop"}}};
    const PreviousDefaults record = vermilion::record_before_make_default(earlier, now, kOwn);
    EXPECT_EQ(entry_for(record, "text/plain").desktop_id, "");
}

TEST(RecordBeforeMakeDefault, ChoicesForOtherTypesAreLeftOut) {
    const DefaultChoices now = {{"text/html", {"firefox.desktop"}}};
    const PreviousDefaults earlier = {{"text/csv", "libreoffice-calc.desktop"}};
    const PreviousDefaults record = vermilion::record_before_make_default(earlier, now, kOwn);
    EXPECT_EQ(record.size(), kDefaultTypes.size());
    EXPECT_EQ(entry_for(record, "text/html").type, "");
    EXPECT_EQ(entry_for(record, "text/csv").type, "");
}

TEST(PlanRevert, NothingWhereTheEditorIsNotTheFirstChoice) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"}};
    const DefaultChoices now = {{"text/plain", {"mousepad.desktop"}},
                                {"text/x-csrc", {"gedit.desktop", kOwn}}};
    Installed installed{{"gedit.desktop"}};
    EXPECT_TRUE(vermilion::plan_revert(record, now, kOwn, std::ref(installed)).empty());
    EXPECT_EQ(installed.asked, 0);
}

TEST(PlanRevert, TheRecordedProgramComesBackWhenItIsInstalled) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"}};
    const DefaultChoices now = {{"text/plain", {kOwn}}};
    Installed installed{{"gedit.desktop"}};
    EXPECT_EQ(vermilion::plan_revert(record, now, kOwn, std::ref(installed)),
              (std::vector<RevertStep>{put_back("text/plain", "gedit.desktop")}));
}

TEST(PlanRevert, AProgramThatIsGoneGivesWayToTheSystemsDefault) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"}};
    const DefaultChoices now = {{"text/plain", {kOwn}}};
    Installed installed{{}};
    EXPECT_EQ(vermilion::plan_revert(record, now, kOwn, std::ref(installed)),
              (std::vector<RevertStep>{removal("text/plain")}));
    EXPECT_EQ(installed.asked, 1);
}

TEST(PlanRevert, NoRecordedProgramGivesWayToTheSystemsDefault) {
    const PreviousDefaults record = {{"text/x-csrc", ""}};
    const DefaultChoices now = {{"text/x-csrc", {kOwn}}, {"text/css", {kOwn}}};
    Installed installed{{""}};
    EXPECT_EQ(vermilion::plan_revert(record, now, kOwn, std::ref(installed)),
              (std::vector<RevertStep>{removal("text/x-csrc"), removal("text/css")}));
    EXPECT_EQ(installed.asked, 0);
}

TEST(PlanRevert, ARecordThatNamesTheEditorIsNotPutBack) {
    const PreviousDefaults record = {{"text/plain", kOwn}};
    const DefaultChoices now = {{"text/plain", {kOwn}}};
    Installed installed{{kOwn}};
    EXPECT_EQ(vermilion::plan_revert(record, now, kOwn, std::ref(installed)),
              (std::vector<RevertStep>{removal("text/plain")}));
    EXPECT_EQ(installed.asked, 0);
}

TEST(PlanRevert, StepsFollowTheOrderOfTheTypes) {
    const DefaultChoices now = {
        {"text/x-changelog", {kOwn}}, {"application/json", {kOwn}}, {"text/plain", {kOwn}}};
    Installed installed{{}};
    EXPECT_EQ(vermilion::plan_revert(PreviousDefaults{}, now, kOwn, std::ref(installed)),
              (std::vector<RevertStep>{removal("text/plain"), removal("application/json"),
                                       removal("text/x-changelog")}));
}

TEST(PlanRevert, TypesOutsideTheListAreLeftAlone) {
    const PreviousDefaults record = {{"text/html", "firefox.desktop"}};
    const DefaultChoices now = {{"text/html", {kOwn}}};
    Installed installed{{"firefox.desktop"}};
    EXPECT_TRUE(vermilion::plan_revert(record, now, kOwn, std::ref(installed)).empty());
    EXPECT_EQ(installed.asked, 0);
}

TEST(PlanRevert, EachRecordedProgramIsAskedAboutOnce) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"},
                                     {"text/x-csrc", "gedit.desktop"},
                                     {"text/css", "gone.desktop"}};
    const DefaultChoices now = {
        {"text/plain", {kOwn}}, {"text/x-csrc", {kOwn}}, {"text/css", {kOwn}}};
    Installed installed{{"gedit.desktop"}};
    EXPECT_EQ(
        vermilion::plan_revert(record, now, kOwn, std::ref(installed)),
        (std::vector<RevertStep>{put_back("text/plain", "gedit.desktop"),
                                 put_back("text/x-csrc", "gedit.desktop"), removal("text/css")}));
    EXPECT_EQ(installed.asked, 3);
}

namespace {

// A mimeapps.list as GIO leaves it after making the editor the default of text/plain, text/x-csrc
// and text/css, with gedit added for text/plain before and a comment of the user's.
const std::string kAfterMakeDefault =
    "# mine\n"
    "[Default Applications]\n"
    "text/plain=io.github.adamjeremy_sk.Vermilion.desktop\n"
    "text/x-csrc=io.github.adamjeremy_sk.Vermilion.desktop\n"
    "text/css=io.github.adamjeremy_sk.Vermilion.desktop\n"
    "\n"
    "[Added Associations]\n"
    "text/plain=gedit.desktop;io.github.adamjeremy_sk.Vermilion.desktop;\n"
    "text/x-csrc=io.github.adamjeremy_sk.Vermilion.desktop;\n"
    "text/css=io.github.adamjeremy_sk.Vermilion.desktop;\n";

} // namespace

TEST(ApplyRevert, NoStepsLeaveTheTextAsItIs) {
    EXPECT_EQ(vermilion::apply_revert(kAfterMakeDefault, {}, kOwn),
              std::optional<std::string>(kAfterMakeDefault));
    EXPECT_EQ(vermilion::apply_revert("not [ a key file", {}, kOwn),
              std::optional<std::string>("not [ a key file"));
}

TEST(ApplyRevert, EachStepEditsTheDefaultAndTheAddedListOfItsTypeOnly) {
    const std::vector<RevertStep> steps = {put_back("text/plain", "gedit.desktop"),
                                           removal("text/x-csrc")};
    EXPECT_EQ(vermilion::apply_revert(kAfterMakeDefault, steps, kOwn),
              std::optional<std::string>("# mine\n"
                                         "[Default Applications]\n"
                                         "text/plain=gedit.desktop\n"
                                         "text/css=io.github.adamjeremy_sk.Vermilion.desktop\n"
                                         "\n"
                                         "[Added Associations]\n"
                                         "text/plain=gedit.desktop;\n"
                                         "text/css=io.github.adamjeremy_sk.Vermilion.desktop;\n"));
}

TEST(ApplyRevert, AProgramPutBackThatWasNeverInTheFileIsWrittenAsTheDefault) {
    const std::string text = "[Default Applications]\n"
                             "text/markdown=io.github.adamjeremy_sk.Vermilion.desktop\n";
    EXPECT_EQ(vermilion::apply_revert(text, {put_back("text/markdown", "mousepad.desktop")}, kOwn),
              std::optional<std::string>("[Default Applications]\n"
                                         "text/markdown=mousepad.desktop\n"));
}

TEST(ApplyRevert, TextThatIsNotAKeyFileIsRefused) {
    EXPECT_EQ(vermilion::apply_revert("not [ a key file", {removal("text/plain")}, kOwn),
              std::nullopt);
}

TEST(ApplyRevert, ThePlanAndTheEditTogetherUndoMakeDefault) {
    const PreviousDefaults record = {{"text/plain", "gedit.desktop"}, {"text/x-csrc", ""}};
    Installed installed{{"gedit.desktop"}};
    const std::vector<RevertStep> steps = vermilion::plan_revert(
        record, vermilion::read_default_choices(kAfterMakeDefault), kOwn, std::ref(installed));
    const std::optional<std::string> text = vermilion::apply_revert(kAfterMakeDefault, steps, kOwn);
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ(text->find(kOwn), std::string::npos);
    const DefaultChoices after = vermilion::read_default_choices(*text);
    EXPECT_EQ(vermilion::first_choice(after, "text/plain"), "gedit.desktop");
    EXPECT_EQ(vermilion::first_choice(after, "text/x-csrc"), "");
    EXPECT_EQ(vermilion::first_choice(after, "text/css"), "");
}
