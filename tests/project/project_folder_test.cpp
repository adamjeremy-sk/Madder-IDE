// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for a project's .vermilion folder: opened and made, refused when it is a link or a file,
// its files reached through it, and a folder that cannot be written.

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <string>
#include <utility>

#include "core/result.h"
#include "project/project_folder.h"
#include "project_test_util.h"

namespace {

using vermilion::FolderBytes;
using vermilion::FolderRead;
using vermilion::FolderWrite;
using vermilion::ProjectFolder;
using vermilion::Result;

class ProjectFolderTest : public project_test::FolderTest {
protected:
    // The folder of the project `name`, which must open.
    ProjectFolder opened(const std::string& name) const {
        Result<ProjectFolder> got = ProjectFolder::open(at(name));
        EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
        return std::move(got).value();
    }

    // The message open() fails with for `name`, or "opened".
    std::string failure(const std::string& name) const {
        const Result<ProjectFolder> got = ProjectFolder::open(at(name));
        return got.is_ok() ? std::string("opened") : got.error().message;
    }
};

TEST_F(ProjectFolderTest, OpensAndNamesItsFiles) {
    make_file("p/.vermilion/user.vpf", "mine");
    const ProjectFolder folder = opened("p");
    EXPECT_EQ(folder.project(), at("p"));
    EXPECT_EQ(folder.path_of("user.vpf"), at("p/.vermilion/user.vpf"));
    EXPECT_EQ(folder.read("user.vpf", 4).bytes, "mine");
    EXPECT_EQ(folder.read("user.vpf", 3).message,
              "Could not read " + at("p/.vermilion/user.vpf") + ": file too large (over 3 bytes)");
    EXPECT_EQ(folder.read("gone", 10).state, FolderRead::Missing);
}

TEST_F(ProjectFolderTest, TheProjectsOwnFolderMayBeReachedThroughLinks) {
    make_folder("real/p/.vermilion");
    make_link("short", "real");
    EXPECT_EQ(opened("short/p").project(), at("real/p"));
    EXPECT_EQ(opened("real/../real/p/").project(), at("real/p"));
}

TEST_F(ProjectFolderTest, AFolderThatIsNotThereIsNamed) {
    EXPECT_EQ(failure("gone"), "Could not read " + at("gone") + ": No such file or directory");
    make_folder("p");
    EXPECT_EQ(failure("p"), "Could not read " + at("p/.vermilion") + ": No such file or directory");
    make_file("f", "x");
    EXPECT_EQ(failure("f"), "Could not read " + at("f") + ": Not a directory");
}

TEST_F(ProjectFolderTest, ALinkOrAFileInItsPlaceIsRefused) {
    make_folder("home/.vermilion");
    make_folder("linked");
    make_link("linked/.vermilion", "../home/.vermilion");
    make_folder("broken");
    make_link("broken/.vermilion", "gone");
    make_file("file/.vermilion", "x");
    EXPECT_EQ(failure("linked"),
              "Could not read " + at("linked/.vermilion") + ": link not allowed");
    EXPECT_EQ(failure("broken"),
              "Could not read " + at("broken/.vermilion") + ": link not allowed");
    EXPECT_EQ(failure("file"), "Could not read " + at("file/.vermilion") + ": Not a directory");
}

TEST_F(ProjectFolderTest, CreateMakesTheFolderOrOpensIt) {
    make_folder("p");
    ASSERT_TRUE(ProjectFolder::create(at("p")).is_ok());
    EXPECT_TRUE(std::filesystem::is_directory(at("p/.vermilion")));
    make_file("p/.vermilion/kept", "x");
    ASSERT_TRUE(ProjectFolder::create(at("p")).is_ok());
    EXPECT_EQ(text_of("p/.vermilion/kept"), "x");
}

TEST_F(ProjectFolderTest, CreateRefusesALinkAndAMissingProject) {
    make_folder("home");
    make_folder("p");
    make_link("p/.vermilion", at("home"));
    const Result<ProjectFolder> linked = ProjectFolder::create(at("p"));
    ASSERT_FALSE(linked.is_ok());
    EXPECT_EQ(linked.error().message,
              "Could not read " + at("p/.vermilion") + ": link not allowed");
    const Result<ProjectFolder> gone = ProjectFolder::create(at("gone"));
    ASSERT_FALSE(gone.is_ok());
    EXPECT_EQ(gone.error().message,
              "Could not write " + at("gone/.vermilion") + ": No such file or directory");
}

// The folder stays the one that was opened, whatever takes its name afterwards.
TEST_F(ProjectFolderTest, AFolderSwappedAfterTheOpenIsNotUsed) {
    make_folder("home");
    make_folder("p/.vermilion");
    const ProjectFolder folder = opened("p");
    std::filesystem::rename(at("p/.vermilion"), at("p/moved"));
    make_link("p/.vermilion", at("home"));
    ASSERT_TRUE(folder.write("user.vpf", "tabs", FolderWrite::Personal).is_ok());
    EXPECT_EQ(text_of("p/moved/user.vpf"), "tabs");
    EXPECT_TRUE(names_in("home").empty());
}

TEST_F(ProjectFolderTest, SetAsideRenamesAndReplaces) {
    make_file("p/.vermilion/user.vpf", "new");
    make_file("p/.vermilion/user.vpf.bad", "old");
    const ProjectFolder folder = opened("p");
    ASSERT_TRUE(folder.set_aside("user.vpf", "user.vpf.bad").is_ok());
    EXPECT_EQ(text_of("p/.vermilion/user.vpf.bad"), "new");
    EXPECT_FALSE(folder.holds("user.vpf"));
    const vermilion::Status again = folder.set_aside("user.vpf", "user.vpf.bad");
    ASSERT_FALSE(again.is_ok());
    EXPECT_EQ(again.error().message,
              "Could not rename " + at("p/.vermilion/user.vpf") + ": No such file or directory");
}

TEST_F(ProjectFolderTest, SetAsideRenamesALinkItself) {
    make_file("secret", "a secret");
    make_folder("p/.vermilion");
    make_link("p/.vermilion/user.vpf", at("secret"));
    ASSERT_TRUE(opened("p").set_aside("user.vpf", "user.vpf.bad").is_ok());
    EXPECT_TRUE(is_link("p/.vermilion/user.vpf.bad"));
    EXPECT_EQ(text_of("secret"), "a secret");
}

TEST_F(ProjectFolderTest, HoldsCountsALinkAndHoldsFolderDoesNot) {
    make_file("p/.vermilion/file", "x");
    make_folder("p/.vermilion/folder");
    make_link("p/.vermilion/link", "folder");
    make_link("p/.vermilion/nowhere", "gone");
    const ProjectFolder folder = opened("p");
    for (const char* name : {"file", "folder", "link", "nowhere"}) {
        EXPECT_TRUE(folder.holds(name)) << name;
        EXPECT_EQ(folder.holds_folder(name), std::string(name) == "folder") << name;
    }
    EXPECT_FALSE(folder.holds("gone"));
    EXPECT_FALSE(folder.holds_folder("gone"));
}

TEST_F(ProjectFolderTest, AMovedFolderStillWorks) {
    make_folder("p/.vermilion");
    make_folder("q/.vermilion");
    ProjectFolder folder = opened("p");
    ProjectFolder other = opened("q");
    other = std::move(folder);
    const ProjectFolder last = std::move(other);
    EXPECT_EQ(last.project(), at("p"));
    ASSERT_TRUE(last.write("f", "x", FolderWrite::Shared).is_ok());
    EXPECT_EQ(text_of("p/.vermilion/f"), "x");
}

TEST_F(ProjectFolderTest, WritableFollowsThePermissions) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root writes everywhere";
    }
    make_folder("p/.vermilion");
    const ProjectFolder folder = opened("p");
    EXPECT_TRUE(folder.writable());
    ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0500), 0);
    EXPECT_FALSE(folder.writable());
    ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0), 0);
    EXPECT_EQ(failure("p"), "Could not read " + at("p/.vermilion") + ": Permission denied");
    ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0700), 0);
}

TEST_F(ProjectFolderTest, ReplaceKeepsTheOldFile) {
    make_file("p/.vermilion/user.vpf", "damaged");
    ASSERT_TRUE(opened("p").replace("user.vpf", "new", "user.vpf.bad").is_ok());
    EXPECT_EQ(text_of("p/.vermilion/user.vpf"), "new");
    EXPECT_EQ(text_of("p/.vermilion/user.vpf.bad"), "damaged");
}

TEST_F(ProjectFolderTest, AProjectIsGoneOnlyWhenNothingIsThere) {
    make_file("here/.vermilion/project.vpf", "not even read");
    make_folder("empty/.vermilion");
    make_folder("odd/.vermilion/project.vpf");
    make_folder("broken/.vermilion");
    make_link("broken/.vermilion/project.vpf", "gone");
    make_file("file", "x");
    for (const char* name : {"here", "odd", "broken"}) {
        EXPECT_FALSE(vermilion::project_is_gone(at(name))) << name;
    }
    for (const char* name : {"empty", "file", "nowhere"}) {
        EXPECT_TRUE(vermilion::project_is_gone(at(name))) << name;
    }
}

TEST_F(ProjectFolderTest, AProjectThatCannotBeLookedAtIsNotGone) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root looks everywhere";
    }
    make_file("locked/p/.vermilion/project.vpf", "x");
    ASSERT_EQ(::chmod(at("locked").c_str(), 0), 0);
    EXPECT_FALSE(vermilion::project_is_gone(at("locked/p")));
    ASSERT_EQ(::chmod(at("locked").c_str(), 0700), 0);
}

} // namespace
