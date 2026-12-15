// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for a file read from an open folder: links, devices, folders and large files refused, and a
// file swapped for a link at the last moment.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <string>
#include <thread>

#include "project/folder_read.h"
#include "project_test_util.h"

namespace {

using vermilion::FolderBytes;
using vermilion::FolderRead;

class FolderReadTest : public project_test::FolderTest {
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

    FolderBytes read(const std::string& name, std::size_t max_bytes = 100) const {
        return vermilion::read_folder_file(folder_, name, "PATH", max_bytes);
    }

    // The message `name` is refused with; a file that is read or missing fails the test.
    std::string refusal(const std::string& name, std::size_t max_bytes = 100) const {
        const FolderBytes got = read(name, max_bytes);
        EXPECT_EQ(got.state, FolderRead::Refused);
        EXPECT_EQ(got.bytes, "");
        return got.message;
    }

    int folder_ = -1;
};

TEST_F(FolderReadTest, ReadsTheBytesAndTheTime) {
    const std::string bytes("a\0b\r\n\xff", 6);
    make_file("d/f", bytes);
    struct timespec times[2] = {{1700000000, 0}, {1700000001, 234567000}};
    ASSERT_EQ(::utimensat(AT_FDCWD, at("d/f").c_str(), times, 0), 0);
    const FolderBytes got = read("f");
    EXPECT_EQ(got.state, FolderRead::Read);
    EXPECT_EQ(got.bytes, bytes);
    EXPECT_EQ(got.mtime_us, 1700000001234567);
    EXPECT_EQ(got.message, "");
}

TEST_F(FolderReadTest, AnEmptyFileIsRead) {
    make_file("d/f", "");
    EXPECT_EQ(read("f").state, FolderRead::Read);
    EXPECT_EQ(read("f").bytes, "");
}

TEST_F(FolderReadTest, AMissingFileIsMissing) {
    const FolderBytes got = read("f");
    EXPECT_EQ(got.state, FolderRead::Missing);
    EXPECT_EQ(got.message, "");
}

TEST_F(FolderReadTest, ALinkIsRefusedWhereverItLeads) {
    make_file("secret", "a secret");
    make_file("d/beside", "beside");
    make_link("d/out", at("secret"));
    make_link("d/in", "beside");
    make_link("d/nowhere", "gone");
    for (const char* name : {"out", "in", "nowhere"}) {
        EXPECT_EQ(refusal(name), "Could not read PATH: link not allowed") << name;
    }
}

// Another program swaps the file for a link, over and over, while it is read: the link is refused
// or the file is read, and what the link leads to never comes back.
TEST_F(FolderReadTest, AFileSwappedForALinkIsNeverReadThroughIt) {
    make_file("secret", "a secret");
    make_file("d/f", "mine");
    make_link("d/other", at("secret"));
    std::atomic<bool> stop{false};
    std::thread swapper([this, &stop] {
        while (!stop) {
            ::renameat2(folder_, "f", folder_, "other", RENAME_EXCHANGE);
        }
    });
    int leaks = 0;
    for (int i = 0; i < 20000; ++i) {
        leaks += read("f").bytes == "a secret" ? 1 : 0;
    }
    stop = true;
    swapper.join();
    EXPECT_EQ(leaks, 0);
}

TEST_F(FolderReadTest, AFolderAndAFifoAreRefused) {
    make_folder("d/sub");
    ASSERT_EQ(::mkfifo(at("d/fifo").c_str(), 0600), 0);
    EXPECT_EQ(refusal("sub"), "Could not read PATH: Is a directory");
    EXPECT_EQ(refusal("fifo"), "Could not read PATH: Not a regular file");
}

TEST_F(FolderReadTest, AFileOverTheLimitIsRefused) {
    make_file("d/f", std::string(2048, 'x'));
    EXPECT_EQ(read("f", 2048).state, FolderRead::Read);
    EXPECT_EQ(refusal("f", 2047), "Could not read PATH: file too large (over 2,047 bytes)");
    EXPECT_EQ(refusal("f", 1024), "Could not read PATH: file too large (over 1 KiB)");
}

TEST_F(FolderReadTest, AFileWithoutPermissionIsRefused) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root reads every file";
    }
    make_file("d/f", "x");
    ASSERT_EQ(::chmod(at("d/f").c_str(), 0), 0);
    EXPECT_EQ(refusal("f"), "Could not read PATH: Permission denied");
}

// An archive can give a file a time that does not fit in microseconds.
TEST_F(FolderReadTest, AnImpossibleTimeIsMovedToOneThatFits) {
    make_file("d/f", "x");
    for (const time_t seconds : {time_t{1} << 62, -(time_t{1} << 62)}) {
        struct timespec times[2] = {{0, 0}, {seconds, 0}};
        ASSERT_EQ(::utimensat(AT_FDCWD, at("d/f").c_str(), times, 0), 0);
        const FolderBytes got = read("f");
        EXPECT_EQ(got.state, FolderRead::Read);
        EXPECT_EQ(got.mtime_us > 0, seconds > 0);
    }
}

} // namespace
