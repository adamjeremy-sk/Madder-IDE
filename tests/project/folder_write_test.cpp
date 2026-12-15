// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for files written into an open folder: the temporary file, the permissions, a write that
// fails halfway, and an old file, link or folder kept under another name.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "core/result.h"
#include "project/folder_write.h"
#include "project_test_util.h"

namespace {

using vermilion::FolderWrite;
using vermilion::Status;

using Names = std::vector<std::string>;

class FolderWriteTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        project_test::FolderTest::SetUp();
        make_folder("d");
        folder_ = ::open(at("d").c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        ASSERT_GE(folder_, 0);
    }

    void TearDown() override {
        ::close(folder_);
        project_test::FolderTest::TearDown();
    }

    // The message write_folder_file() fails with, or an empty string.
    std::string write(const std::string& name, const std::string& bytes,
                      FolderWrite how = FolderWrite::Shared) const {
        const Status got = vermilion::write_folder_file(folder_, name, "PATH", bytes, how);
        return got.is_ok() ? std::string() : got.error().message;
    }

    // The message replace_folder_file() fails with, or an empty string; the old one goes to "old".
    std::string replace(const std::string& name, const std::string& bytes) const {
        const Status got = vermilion::replace_folder_file(folder_, name, "PATH", bytes, "old");
        return got.is_ok() ? std::string() : got.error().message;
    }

    // The message move_aside() fails with, or an empty string.
    std::string aside(const std::string& name, const std::string& to) const {
        const Status got = vermilion::move_aside(folder_, name, "PATH", to);
        return got.is_ok() ? std::string() : got.error().message;
    }

    // How many files this process has open.
    static std::ptrdiff_t open_files() {
        return std::distance(std::filesystem::directory_iterator("/proc/self/fd"),
                             std::filesystem::directory_iterator());
    }

    int folder_ = -1;
};

TEST_F(FolderWriteTest, WritesAndReplacesAFile) {
    const std::string bytes("new\0\xff\n", 6);
    EXPECT_EQ(write("f", "old, and longer than the new text"), "");
    EXPECT_EQ(write("f", bytes), "");
    EXPECT_EQ(text_of("d/f"), bytes);
    EXPECT_EQ(names_in("d"), Names{"f"});
}

TEST_F(FolderWriteTest, APersonalFileIsPrivate) {
    const mode_t before = ::umask(022);
    EXPECT_EQ(write("shared", "x"), "");
    EXPECT_EQ(write("new", "x", FolderWrite::NewOnly), "");
    EXPECT_EQ(write("mine", "x", FolderWrite::Personal), "");
    ::umask(before);
    EXPECT_EQ(mode_of("d/shared"), 0644u);
    EXPECT_EQ(mode_of("d/new"), 0644u);
    EXPECT_EQ(mode_of("d/mine"), 0600u);
}

TEST_F(FolderWriteTest, AWriteReplacesALinkAndNotItsTarget) {
    make_file("bashrc", "mine");
    make_link("d/f", at("bashrc"));
    EXPECT_EQ(write("f", "tabs"), "");
    EXPECT_FALSE(is_link("d/f"));
    EXPECT_EQ(text_of("d/f"), "tabs");
    EXPECT_EQ(text_of("bashrc"), "mine");
}

TEST_F(FolderWriteTest, NewOnlyNeverReplaces) {
    make_file("d/f", "old");
    make_link("d/nowhere", "gone");
    EXPECT_EQ(write("f", "new", FolderWrite::NewOnly), "Could not write PATH: File exists");
    EXPECT_EQ(write("nowhere", "new", FolderWrite::NewOnly), "Could not write PATH: File exists");
    EXPECT_EQ(text_of("d/f"), "old");
    EXPECT_TRUE(is_link("d/nowhere"));
    EXPECT_EQ(names_in("d"), (Names{"f", "nowhere"}));
}

TEST_F(FolderWriteTest, AFolderInTheWayStaysAndNothingIsLeft) {
    make_file("d/f/inside", "x");
    EXPECT_EQ(write("f", "new"), "Could not write PATH: Is a directory");
    EXPECT_EQ(text_of("d/f/inside"), "x");
    EXPECT_EQ(names_in("d"), Names{"f"});
}

// A limit on the size of a file stands in for a full disk: the write stops halfway.
TEST_F(FolderWriteTest, AWriteThatFailsHalfwayLeavesTheOldFile) {
    make_file("d/f", "old");
    const std::ptrdiff_t before = open_files();
    const std::string message =
        with_small_files(4096, [this] { return write("f", std::string(10000, 'x')); });
    EXPECT_EQ(open_files(), before);
    EXPECT_EQ(message, "Could not write PATH: File too large");
    EXPECT_EQ(text_of("d/f"), "old");
    EXPECT_EQ(names_in("d"), Names{"f"});
}

TEST_F(FolderWriteTest, AFolderWithoutPermissionTakesNoFile) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root writes everywhere";
    }
    ASSERT_EQ(::chmod(at("d").c_str(), 0500), 0);
    EXPECT_EQ(write("f", "x"), "Could not write PATH: Permission denied");
    ASSERT_EQ(::chmod(at("d").c_str(), 0700), 0);
    EXPECT_TRUE(names_in("d").empty());
}

TEST_F(FolderWriteTest, ReplaceKeepsWhateverWasThere) {
    make_file("secret", "a secret");
    make_file("d/file", "damaged");
    EXPECT_EQ(replace("file", "new"), "");
    EXPECT_EQ(text_of("d/file"), "new");
    EXPECT_EQ(mode_of("d/file"), 0600u);
    EXPECT_EQ(text_of("d/old"), "damaged");

    make_link("d/link", at("secret"));
    EXPECT_EQ(replace("link", "new"), "");
    EXPECT_EQ(text_of("d/link"), "new");
    EXPECT_FALSE(is_link("d/link"));
    EXPECT_TRUE(is_link("d/old"));
    EXPECT_EQ(text_of("secret"), "a secret");

    make_file("d/folder/inside", "x");
    EXPECT_EQ(replace("folder", "new"), "");
    EXPECT_EQ(text_of("d/folder"), "new");
    EXPECT_EQ(text_of("d/old.1/inside"), "x");
    EXPECT_EQ(names_in("d"), (Names{"file", "folder", "link", "old", "old.1"}));
}

TEST_F(FolderWriteTest, ReplaceWithNothingThereWrites) {
    EXPECT_EQ(replace("f", "new"), "");
    EXPECT_EQ(text_of("d/f"), "new");
    EXPECT_EQ(names_in("d"), Names{"f"});
}

TEST_F(FolderWriteTest, AReplaceThatFailsChangesNothing) {
    make_file("d/f", "damaged");
    make_file("d/old", "an older one");
    const std::string message =
        with_small_files(4096, [this] { return replace("f", std::string(10000, 'x')); });
    EXPECT_EQ(message, "Could not write PATH: File too large");
    EXPECT_EQ(text_of("d/f"), "damaged");
    EXPECT_EQ(text_of("d/old"), "an older one");
    EXPECT_EQ(names_in("d"), (Names{"f", "old"}));

    // Someone has taken every name the old one could get.
    std::filesystem::remove(at("d/old"));
    make_file("d/old/inside", "x");
    for (int i = 1; i <= 99; ++i) {
        make_file("d/old." + std::to_string(i), "x");
    }
    EXPECT_EQ(replace("f", "new"), "Could not rename PATH: File exists");
    EXPECT_EQ(text_of("d/f"), "damaged");
    EXPECT_EQ(names_in("d").size(), 101u);
}

// A crash between two renames would leave the name empty: there is no such moment.
TEST_F(FolderWriteTest, TheNameIsNeverEmptyWhileItIsReplaced) {
    make_file("d/a", "a");
    make_file("d/b", "b");
    if (::renameat2(folder_, "a", folder_, "b", RENAME_EXCHANGE) != 0) {
        GTEST_SKIP() << "this file system cannot exchange two names";
    }
    make_file("d/f", "0");
    std::atomic<bool> stop{false};
    std::atomic<int> gone{0};
    std::thread watcher([this, &stop, &gone] {
        struct stat st {};
        while (!stop) {
            gone += ::fstatat(folder_, "f", &st, AT_SYMLINK_NOFOLLOW) == 0 ? 0 : 1;
        }
    });
    for (int i = 0; i < 300; ++i) {
        EXPECT_EQ(replace("f", std::to_string(i)), "");
    }
    stop = true;
    watcher.join();
    EXPECT_EQ(gone, 0);
}

TEST_F(FolderWriteTest, MoveAsideTakesANumberWhenAFolderIsInTheWay) {
    make_file("d/f", "file");
    make_file("d/bad/inside", "x");
    EXPECT_EQ(aside("f", "bad"), "");
    EXPECT_EQ(text_of("d/bad.1"), "file");
    make_file("d/g/inside", "folder");
    EXPECT_EQ(aside("g", "bad.1"), "");
    EXPECT_EQ(text_of("d/bad.1.1/inside"), "folder");
    make_file("d/h", "again");
    EXPECT_EQ(aside("h", "bad"), "");
    EXPECT_EQ(text_of("d/bad.2"), "again");
    EXPECT_EQ(aside("gone", "bad"), "Could not rename PATH: No such file or directory");
    make_file("d/whole/inside", "y");
    EXPECT_EQ(aside("whole", "free"), "");
    EXPECT_EQ(text_of("d/free/inside"), "y");
    EXPECT_EQ(names_in("d"), (Names{"bad", "bad.1", "bad.1.1", "bad.2", "free"}));
}

} // namespace
