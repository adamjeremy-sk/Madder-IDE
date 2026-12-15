// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the list of known projects: its order, its limits, and state.ini's lines, damaged ones
// included.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/settings_file.h"
#include "project/project_list.h"
#include "project_test_util.h"

namespace {

using vermilion::KnownProject;
using vermilion::ProjectList;
using vermilion::SettingsFile;

// A token of 32 digits that ends in `n`.
std::string token(int n) {
    std::string digits = std::to_string(n);
    return std::string(32 - digits.size(), '0') + digits;
}

KnownProject project(int n) {
    return {"/p/" + std::to_string(n), "Project " + std::to_string(n), token(n)};
}

// The paths of the list, in its order.
std::vector<std::string> paths(const ProjectList& list) {
    std::vector<std::string> found;
    for (const KnownProject& entry : list.entries()) {
        found.push_back(entry.path);
    }
    return found;
}

TEST(ProjectListTest, TheNewestComesFirst) {
    ProjectList list;
    for (int n : {1, 2, 3, 1}) {
        EXPECT_TRUE(list.put_first(project(n)));
    }
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/3", "/p/2"}));
    EXPECT_TRUE(list.remove("/p/3"));
    EXPECT_FALSE(list.remove("/p/3"));
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/2"}));
}

TEST(ProjectListTest, AnEntryTakesThePlaceOfItsPathAndItsToken) {
    ProjectList list;
    for (int n : {1, 2, 3}) {
        list.put_first(project(n));
    }
    EXPECT_TRUE(list.put_first({"/p/1", "Moved", token(2)}));
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/3"}));
    EXPECT_EQ(list.with_path("/p/1")->name, "Moved");
    EXPECT_EQ(list.with_path("/p/1")->token, token(2));
    EXPECT_EQ(list.with_path("/p/2"), nullptr);
    EXPECT_EQ(list.with_path("/p/3")->token, token(3));
}

TEST(ProjectListTest, AnEntryOfTheListCanBePutFirst) {
    ProjectList list;
    for (int n : {1, 2, 3}) {
        list.put_first(project(n));
    }
    EXPECT_TRUE(list.put_first(*list.with_path("/p/1")));
    EXPECT_EQ(list.entries()[0], project(1));
    EXPECT_EQ(list.entries().size(), 3u);
}

TEST(ProjectListTest, WhatStateIniCannotGiveBackIsRefused) {
    ProjectList list;
    list.put_first(project(1));
    EXPECT_FALSE(list.put_first({"p/2", "Two", token(2)}));
    EXPECT_FALSE(list.put_first({"/p/1", "a\nb", token(2)}));
    EXPECT_FALSE(list.put_first({"/p/1", "", token(2)}));
    EXPECT_FALSE(list.put_first({"/p/1", "Two", "2"}));
    ASSERT_EQ(list.entries().size(), 1u);
    EXPECT_EQ(list.entries()[0], project(1));
}

TEST(ProjectListTest, TheOldestIsDroppedPastTheLimit) {
    ProjectList list;
    for (int n = 0; n < 201; ++n) {
        list.put_first(project(n));
    }
    EXPECT_EQ(list.entries().size(), 200u);
    EXPECT_EQ(list.entries().front(), project(200));
    EXPECT_EQ(list.entries().back(), project(1));
}

class ProjectListFile : public project_test::FolderTest {
protected:
    // The list once it has been saved and loaded.
    ProjectList saved(const ProjectList& list) const {
        SettingsFile file(at("state.ini"));
        file.load();
        vermilion::store_projects(list, file, "ide");
        EXPECT_TRUE(file.save().is_ok());
        SettingsFile again(at("state.ini"));
        EXPECT_EQ(again.load(), vermilion::SettingsLoad::Loaded);
        return vermilion::load_projects(again, "ide");
    }
};

TEST_F(ProjectListFile, EveryPathAndNameComesBack) {
    ProjectList list;
    list.put_first({"/p/a b\\c%20", "back\\slash  two", token(1)});
    list.put_first({"/p/\xff\xfe", "caf\xc3\xa9 = #1; [x]", token(2)});
    list.put_first({"/", "Root", token(3)});
    list.put_first({"/p/line\nfeed", "L", token(4)});
    EXPECT_EQ(saved(list).entries(), list.entries());
    EXPECT_TRUE(saved(ProjectList()).entries().empty());
}

TEST_F(ProjectListFile, TheLongestPathsStayWithinTheirShare) {
    ProjectList list;
    for (int n = 0; n < 60; ++n) {
        std::string path = "/" + std::to_string(n);
        while (path.size() < 4000) {
            path += "/\xe6\x97\xa5\xe6\x9c\xac";
        }
        EXPECT_TRUE(list.put_first({path, std::string(100, '\\'), token(n)}));
    }
    EXPECT_GE(list.entries().size(), 10u);
    EXPECT_LT(list.entries().size(), 13u);
    EXPECT_EQ(list.entries().front().token, token(59));
    EXPECT_EQ(saved(list).entries(), list.entries());
    EXPECT_LE(text_of("state.ini").size(), vermilion::kProjectListBytes + 64);
}

// A backslash takes two bytes in state.ini, so names of them count double.
TEST_F(ProjectListFile, NamesOfBackslashesStayWithinTheirShare) {
    ProjectList list;
    for (int n = 0; n < 200; ++n) {
        const std::string path = "/" + std::to_string(1000 + n) + std::string(485, 'x');
        EXPECT_TRUE(list.put_first({path, std::string(100, '\\'), token(n)}));
    }
    EXPECT_GT(list.entries().size(), 170u);
    EXPECT_EQ(saved(list).entries(), list.entries());
    EXPECT_LE(text_of("state.ini").size(), vermilion::kProjectListBytes + 64);
}

TEST_F(ProjectListFile, ALineOfAnotherFormIsDropped) {
    SettingsFile file(at("state.ini"));
    file.set_string("ide", "projects",
                    token(1) + " file:///p/1 One\n\nnonsense\n" + token(2) + " file:///p/2\n" +
                        token(2) + " file://host/p/2 Two\n" + token(2) + " /p/2 Two\n" +
                        "2 file:///p/2 Two\n" + token(2) + " file:///p/2  Two\n" + token(1) +
                        " file:///p/9 Same token\n" + token(8) + " file:///p/1 Same path\n" +
                        token(3) + " file:///p/3 Number Three");
    const ProjectList list = vermilion::load_projects(file, "ide");
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/3"}));
    EXPECT_EQ(list.entries()[0].name, "One");
    EXPECT_EQ(list.entries()[1].name, "Number Three");
    EXPECT_TRUE(vermilion::load_projects(file, "light").entries().empty());
}

} // namespace
