// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for links on the way to the recovery copies (LB-12): refused in the place of Vermilion's
// own two folders, followed above them; and for the open folder itself.

#include <gtest/gtest.h>

#include <sys/stat.h>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

#include "core/recovery_folder.h"
#include "core/recovery_store.h"
#include "recovery_file_test_util.h"
#include "recovery_store_test_util.h"

namespace {

namespace fs = std::filesystem;
using store_test::mode_of;
using store_test::Names;
using store_test::names_in;
using store_test::put;
using store_test::slurp;
using vermilion::RecoveryFolder;
using vermilion::RecoveryProgram;
using vermilion::RecoveryStore;
using vermilion::Result;

constexpr char kLink[] = "open folder: a link, or not a folder";

// How many files and folders this process has open.
std::size_t open_files() {
    return names_in("/proc/self/fd").size();
}

// root_ stands for ~/.local/state; `elsewhere` is a folder beside the recovery folders that holds
// a copy and a leftover, where no store may reach.
class RecoveryLinks : public store_test::RecoveryStoreTest {
protected:
    void SetUp() override {
        RecoveryStoreTest::SetUp();
        elsewhere_ = root_ + "/elsewhere";
        fs::create_directories(elsewhere_ + "/light");
        for (const std::string& folder : {elsewhere_, elsewhere_ + "/light"}) {
            put(folder + "/a.vrec", recovery_test::valid_file());
            put(folder + "/.vrec-tmp-AAAAAA", "x");
        }
    }

    std::string recovery() const { return vermilion::recovery_root(root_); }
    RecoveryStore store() const { return RecoveryStore(recovery(), RecoveryProgram::Light); }

    // Every operation of store() is refused, and `target`, where the link leads, stays as it is.
    void expect_refused(const std::string& target) const {
        const Names before = names_in(target);
        const vermilion::Status written =
            store().write("b", recovery_test::untitled_header(0), "unsaved text");
        ASSERT_FALSE(written.is_ok());
        EXPECT_EQ(written.error().message, kLink);
        const auto listed = store().list();
        ASSERT_FALSE(listed.is_ok());
        EXPECT_EQ(listed.error().message, kLink);
        EXPECT_FALSE(store().read_header("a").is_ok());
        EXPECT_FALSE(store().read("a").is_ok());
        EXPECT_FALSE(store().remove("a").is_ok());
        EXPECT_EQ(store().remove_leftovers(), std::size_t(0));
        EXPECT_EQ(names_in(target), before);
    }

    std::string elsewhere_;
};

TEST_F(RecoveryLinks, ALinkInThePlaceOfTheProgramsFolderIsRefused) {
    fs::create_directories(recovery());
    fs::create_directory_symlink(elsewhere_, recovery() + "/light");
    expect_refused(elsewhere_);
}

TEST_F(RecoveryLinks, ALinkInThePlaceOfTheRecoveryFolderIsRefused) {
    fs::create_directories(root_ + "/vermilion");
    fs::create_directory_symlink(elsewhere_, recovery());
    expect_refused(elsewhere_ + "/light");
}

// The person keeps ~/.local/state, or the folder vermilion in it, somewhere else.
TEST_F(RecoveryLinks, ALinkAboveTheRecoveryFolderIsFollowed) {
    fs::create_directories(root_ + "/other disk");
    fs::create_directory_symlink(root_ + "/other disk", root_ + "/vermilion");
    ASSERT_TRUE(store().write("b", recovery_test::untitled_header(0), "unsaved text").is_ok());
    EXPECT_EQ(names_in(root_ + "/other disk/recovery/light"), Names{"b.vrec"});
    EXPECT_EQ(mode_of(root_ + "/other disk/recovery"), 0700u);
    EXPECT_EQ(mode_of(root_ + "/other disk/recovery/light"), 0700u);
    ASSERT_TRUE(store().read("b").is_ok());
    EXPECT_EQ(store().read("b").value().text, "unsaved text");
    EXPECT_TRUE(store().remove("b").is_ok());
    EXPECT_TRUE(names_in(root_ + "/other disk/recovery/light").empty());
}

TEST_F(RecoveryLinks, NothingIsMadeThroughALinkToNothing) {
    fs::create_directories(recovery());
    fs::create_directory_symlink(root_ + "/gone", recovery() + "/light");
    EXPECT_FALSE(store().write("b", recovery_test::untitled_header(0), "x").is_ok());
    EXPECT_FALSE(fs::exists(root_ + "/gone"));
    EXPECT_FALSE(store().list().is_ok());
}

TEST_F(RecoveryLinks, AFileInThePlaceOfAFolderIsRefused) {
    fs::create_directories(recovery());
    put(recovery() + "/light", "a file");
    EXPECT_FALSE(store().write("b", recovery_test::untitled_header(0), "x").is_ok());
    EXPECT_FALSE(store().list().is_ok());
    EXPECT_EQ(slurp(recovery() + "/light"), "a file");
}

// Once open, the folder is worked in wherever its path leads: a link put there changes nothing.
TEST_F(RecoveryLinks, AnOpenFolderIsNotLeftForALink) {
    fs::create_directories(recovery());
    const std::string path = recovery() + "/light";
    Result<RecoveryFolder> folder = RecoveryFolder::make(path);
    ASSERT_TRUE(folder.is_ok());
    fs::rename(path, recovery() + "/moved");
    fs::create_directory_symlink(elsewhere_, path);
    EXPECT_TRUE(folder.value().write("b.vrec", ".t-", "head ", "text").is_ok());
    EXPECT_EQ(slurp(recovery() + "/moved/b.vrec"), "head text");
    EXPECT_EQ(mode_of(recovery() + "/moved/b.vrec"), 0600u);
    EXPECT_TRUE(folder.value().remove("a.vrec").is_ok()); // none in this folder
    EXPECT_EQ(names_in(elsewhere_), (Names{".vrec-tmp-AAAAAA", "a.vrec", "light"}));
}

TEST_F(RecoveryLinks, AFolderThatIsNotThereIsNothingNotAnError) {
    Result<std::optional<RecoveryFolder>> none = RecoveryFolder::open(recovery() + "/light");
    ASSERT_TRUE(none.is_ok());
    EXPECT_FALSE(none.value().has_value());
    fs::create_directories(recovery());
    Result<std::optional<RecoveryFolder>> still = RecoveryFolder::open(recovery() + "/light");
    ASSERT_TRUE(still.is_ok());
    EXPECT_FALSE(still.value().has_value());
    EXPECT_TRUE(names_in(recovery()).empty());
}

TEST_F(RecoveryLinks, AFailedRenameLeavesNoFileBehind) {
    fs::create_directories(recovery() + "/light/b.vrec/full");
    EXPECT_FALSE(store().write("b", recovery_test::untitled_header(0), "x").is_ok());
    EXPECT_EQ(names_in(recovery() + "/light"), Names{"b.vrec"});
}

TEST_F(RecoveryLinks, NothingStaysOpen) {
    const std::size_t before = open_files();
    ASSERT_TRUE(store().write("b", recovery_test::untitled_header(0), "x").is_ok());
    fs::create_directories(recovery() + "/light/c.vrec/full");
    EXPECT_FALSE(store().write("c", recovery_test::untitled_header(0), "x").is_ok());
    EXPECT_TRUE(store().list().is_ok());
    EXPECT_TRUE(store().read("b").is_ok());
    EXPECT_FALSE(store().read("c").is_ok());
    EXPECT_FALSE(store().read("none").is_ok());
    EXPECT_TRUE(store().remove("b").is_ok());
    EXPECT_EQ(store().remove_leftovers(), std::size_t(0));
    {
        Result<RecoveryFolder> one = RecoveryFolder::make(recovery() + "/light");
        Result<RecoveryFolder> two = RecoveryFolder::make(recovery() + "/light");
        ASSERT_TRUE(one.is_ok() && two.is_ok());
        EXPECT_EQ(open_files(), before + 2);
        one.value() = std::move(two.value());
        RecoveryFolder three = std::move(one.value());
        EXPECT_TRUE(three.entries().is_ok());
    }
    EXPECT_EQ(open_files(), before);
    fs::remove_all(recovery() + "/light");
    fs::create_directory_symlink(elsewhere_, recovery() + "/light");
    EXPECT_FALSE(store().list().is_ok());
    EXPECT_FALSE(store().write("b", recovery_test::untitled_header(0), "x").is_ok());
    EXPECT_EQ(open_files(), before);
}

} // namespace
