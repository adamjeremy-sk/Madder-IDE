// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for where a file is in a project: links followed, names kept, files gone, and the tabs and
// folders kept at a close and brought back.

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <optional>
#include <string>
#include <vector>

#include "core/last_tabs.h"
#include "project/project_places.h"
#include "project/user_file.h"
#include "project_test_util.h"

namespace {

using madder::PlaceKind;
using madder::UserFile;
using vermilion::LastTabs;

using Place = std::optional<std::string>;
using Names = std::vector<std::string>;

// A project p with two files, and a folder home beside it.
class ProjectPlaces : public project_test::FolderTest {
protected:
    void SetUp() override {
        project_test::FolderTest::SetUp();
        make_file("p/src/main.cpp", "x");
        make_file("p/top.txt", "x");
        make_file("home/secret", "a secret");
        make_file("pp/beside", "x");
    }

    Place place(const std::string& name) const {
        return madder::place_in_project(at("p"), at(name));
    }

    PlaceKind look(const std::string& place) const { return madder::look_at_place(at("p"), place); }
};

TEST_F(ProjectPlaces, FilesAndFoldersInTheProjectHaveAPlace) {
    EXPECT_EQ(place("p/src/main.cpp"), Place("src/main.cpp"));
    EXPECT_EQ(place("p/src"), Place("src"));
    EXPECT_EQ(place("p/./src//main.cpp"), Place("src/main.cpp"));
    EXPECT_EQ(place("home/../p/top.txt"), Place("top.txt"));
}

TEST_F(ProjectPlaces, WhatIsOutsideHasNone) {
    for (const char* name : {"home/secret", "pp/beside", "p", "p/", "p/../home/secret", "gone/x"}) {
        EXPECT_EQ(place(name), std::nullopt) << name;
    }
    EXPECT_EQ(madder::place_in_project(at("p"), "/"), std::nullopt);
}

TEST_F(ProjectPlaces, ALinkIsJudgedByWhereItLeads) {
    make_link("p/key", at("home/secret"));
    make_link("p/house", at("home"));
    make_link("p/short.cpp", "src/main.cpp");
    make_link("home/way", at("p/src"));
    EXPECT_EQ(place("p/key"), std::nullopt);
    EXPECT_EQ(place("p/house/secret"), std::nullopt);
    EXPECT_EQ(place("p/short.cpp"), Place("short.cpp"));
    EXPECT_EQ(place("home/way/main.cpp"), Place("src/main.cpp"));
}

// "p/house/../x" is home's neighbour x by the links, and p/x by the text alone.
TEST_F(ProjectPlaces, DotsAfterALinkNeverNameAnotherFile) {
    make_folder("p/src/deep");
    make_file("p/src/x", "inside");
    make_file("p/x", "another");
    make_link("p/way", "src/deep");
    EXPECT_EQ(place("p/way/../x"), Place("src/x"));
}

TEST_F(ProjectPlaces, AFileThatIsGoneCountsByItsFolder) {
    EXPECT_EQ(place("p/src/gone.cpp"), Place("src/gone.cpp"));
    EXPECT_EQ(place("home/gone"), std::nullopt);
    EXPECT_EQ(place("p/gone/gone.cpp"), std::nullopt);
}

TEST_F(ProjectPlaces, LookingAtAPlace) {
    make_link("p/key", at("home/secret"));
    make_link("p/house", at("home"));
    make_link("p/self", ".");
    EXPECT_EQ(look("src/main.cpp"), PlaceKind::Inside);
    EXPECT_EQ(look("self"), PlaceKind::Inside);
    EXPECT_EQ(look("key"), PlaceKind::Outside);
    EXPECT_EQ(look("house/secret"), PlaceKind::Outside);
    EXPECT_EQ(look("gone"), PlaceKind::Missing);
}

TEST_F(ProjectPlaces, ALinkToNothingIsMissing) {
    make_link("p/broken", at("home/gone"));
    EXPECT_EQ(look("broken"), PlaceKind::Missing);
    EXPECT_EQ(look("top.txt/x"), PlaceKind::Missing);
}

// The system follows the links one by one and opens the file, although its real path on the way is
// longer than any path may be, so realpath() gives nothing: that is not Missing.
TEST_F(ProjectPlaces, AFileBehindTooLongAPathIsOutside) {
    const std::string name(200, 'x');
    std::string half;
    for (int i = 0; i < 12; ++i) {
        half += (i == 0 ? "" : "/") + name;
    }
    make_folder("p/deep/" + half);
    make_link("p/one", "deep/" + half);
    make_folder("p/one/" + half);
    make_link("p/one/two", half);
    make_link("p/one/two/key", at("home/secret"));
    ASSERT_EQ(text_of("p/one/two/key"), "a secret");
    EXPECT_EQ(look("one/two/key"), PlaceKind::Outside);
    EXPECT_EQ(place("p/one/two/key"), std::nullopt);
    make_link("p/far", "one/two/key");
    ASSERT_EQ(text_of("p/far"), "a secret");
    EXPECT_EQ(look("far"), PlaceKind::Outside);
    EXPECT_EQ(place("p/far"), std::nullopt);
    UserFile file;
    file.tabs = {"one/two/key", "top.txt"};
    EXPECT_EQ(madder::remembered_tabs(at("p"), file).paths, Names{at("p/top.txt")});
}

TEST_F(ProjectPlaces, WhatCannotBeLookedAtIsOutside) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root looks everywhere";
    }
    make_link("p/house", at("home"));
    ASSERT_EQ(::chmod(at("home").c_str(), 0), 0);
    EXPECT_EQ(look("house/secret"), PlaceKind::Outside);
    EXPECT_EQ(place("p/house/secret"), std::nullopt);
    ASSERT_EQ(::chmod(at("home").c_str(), 0700), 0);
}

TEST_F(ProjectPlaces, ARootProjectHoldsEverything) {
    EXPECT_EQ(madder::place_in_project("/", at("home/secret")), Place(at("home/secret").substr(1)));
    EXPECT_EQ(madder::look_at_place("/", at("home/secret").substr(1)), PlaceKind::Inside);
    EXPECT_EQ(madder::place_in_project("/", "/"), std::nullopt);
}

TEST_F(ProjectPlaces, TheTabsOfOutsideFilesAreNotKept) {
    const vermilion::LastTabs tabs{{at("p/top.txt"), at("home/secret"), at("p/src/main.cpp")}, 2};
    const UserFile kept =
        madder::remember_places(at("p"), tabs, {at("p/src"), at("home"), at("p")}, "t");
    EXPECT_EQ(kept.token, "t");
    EXPECT_EQ(kept.tabs, (Names{"top.txt", "src/main.cpp"}));
    EXPECT_EQ(kept.active, std::optional<std::size_t>(1));
    EXPECT_EQ(kept.folders, Names{"src"});
    const vermilion::LastTabs outside{{at("p/top.txt"), at("home/secret")}, 1};
    EXPECT_EQ(madder::remember_places(at("p"), outside, {}, "t").active, std::nullopt);
    EXPECT_EQ(madder::remember_places(at("p"), vermilion::LastTabs{}, {}, "t").active,
              std::nullopt);
}

TEST_F(ProjectPlaces, ATabThatLeadsOutNeverComesBack) {
    make_link("p/key", at("home/secret"));
    UserFile file;
    file.tabs = {"key", "gone.cpp", "top.txt"};
    file.active = 2;
    EXPECT_EQ(madder::remembered_tabs(at("p"), file),
              (vermilion::LastTabs{{at("p/gone.cpp"), at("p/top.txt")}, 1}));
    file.active = 0;
    EXPECT_EQ(madder::remembered_tabs(at("p"), file),
              (vermilion::LastTabs{{at("p/gone.cpp"), at("p/top.txt")}, 0}));
    EXPECT_EQ(madder::remembered_tabs(at("p"), UserFile{}), vermilion::LastTabs{});
}

TEST_F(ProjectPlaces, OnlyFoldersInTheProjectAreOpenedAgain) {
    make_link("p/house", at("home"));
    make_link("p/way", "src");
    UserFile file;
    file.folders = {"src", "house", "top.txt", "gone", "way"};
    EXPECT_EQ(madder::remembered_folders(at("p"), file), (Names{at("p/src"), at("p/way")}));
}

} // namespace
