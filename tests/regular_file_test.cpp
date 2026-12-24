// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for RegularFile and for hash_file_blocking on paths that are not regular files (LB-3),
// for the look before the open (F8) and for the time of the open file (F1).

#include <gtest/gtest.h>

#include <fcntl.h>
#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "core/file_hash.h"
#include "core/regular_file.h"
#include "core/result.h"

namespace {

using vermilion::FileHash;
using vermilion::hash_file_blocking;
using vermilion::RegularFile;
using vermilion::Result;
using vermilion::Status;

// A test that would hang on a FIFO ends the test program instead: SIGALRM's default action.
constexpr unsigned kHangSeconds = 10;

// A sample that is not periodic: byte i is (i * 7 + i / 13) % 251.
std::string sample_bytes(std::size_t length) {
    std::string bytes;
    for (std::size_t i = 0; i < length; ++i) {
        bytes.push_back(static_cast<char>((i * 7 + i / 13) % 251));
    }
    return bytes;
}

// How many files this process has open.
int open_files() {
    GDir* dir = g_dir_open("/proc/self/fd", 0, nullptr);
    if (dir == nullptr) {
        return -1;
    }
    int count = 0;
    while (g_dir_read_name(dir) != nullptr) {
        ++count;
    }
    g_dir_close(dir);
    return count;
}

// Every byte the file gives, read `capacity` bytes at a time; `reads` counts the calls.
std::string read_all(RegularFile& file, std::size_t capacity, int* reads = nullptr) {
    std::string out;
    std::vector<char> buffer(capacity);
    for (int i = 0; i < 100000; ++i) {
        Result<std::size_t> n = file.read(buffer.data(), buffer.size());
        EXPECT_TRUE(n.is_ok());
        if (reads != nullptr) {
            ++*reads;
        }
        if (!n.is_ok() || n.value() == 0) {
            break;
        }
        out.append(buffer.data(), n.value());
    }
    return out;
}

class RegularFileTest : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-regular-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        folder_ = made;
    }

    void TearDown() override {
        for (const std::string& name : names_) {
            g_unlink((folder_ + "/" + name).c_str());
        }
        g_rmdir(folder_.c_str());
    }

    // The path of `name` in the test's folder, removed again after the test.
    std::string path(const std::string& name) {
        names_.push_back(name);
        return folder_ + "/" + name;
    }

    std::string write_file(const std::string& name, const std::string& bytes) {
        const std::string p = path(name);
        std::ofstream(p, std::ios::binary) << bytes;
        return p;
    }

    std::string fifo(const std::string& name) {
        const std::string p = path(name);
        EXPECT_EQ(mkfifo(p.c_str(), 0600), 0);
        return p;
    }

    std::string link_to(const std::string& name, const std::string& target) {
        const std::string p = path(name);
        EXPECT_EQ(symlink(target.c_str(), p.c_str()), 0);
        return p;
    }

    std::string folder_;
    std::vector<std::string> names_;
};

TEST_F(RegularFileTest, ReadsARegularFileWhole) {
    const std::string bytes = sample_bytes(100000);
    const std::string p = write_file("a.bin", bytes);
    RegularFile file;
    ASSERT_TRUE(file.open(p).is_ok());
    EXPECT_EQ(file.size(), 100000u);
    EXPECT_EQ(read_all(file, 64 * 1024), bytes);
}

TEST_F(RegularFileTest, EmptyFileGivesNothing) {
    const std::string p = write_file("empty.txt", "");
    RegularFile file;
    ASSERT_TRUE(file.open(p).is_ok());
    EXPECT_EQ(file.size(), 0u);
    int reads = 0;
    EXPECT_EQ(read_all(file, 16, &reads), "");
    EXPECT_EQ(reads, 1);
}

TEST_F(RegularFileTest, SmallCapacityReadsInPieces) {
    const std::string p = write_file("ten.txt", "0123456789");
    RegularFile file;
    ASSERT_TRUE(file.open(p).is_ok());
    char buffer[3];
    std::vector<std::size_t> sizes;
    for (int i = 0; i < 6; ++i) {
        Result<std::size_t> n = file.read(buffer, sizeof buffer);
        ASSERT_TRUE(n.is_ok());
        sizes.push_back(n.value());
    }
    EXPECT_EQ(sizes, (std::vector<std::size_t>{3, 3, 3, 1, 0, 0}));
    EXPECT_EQ(std::string(buffer, 1), "9");
}

TEST_F(RegularFileTest, StopsAtTheSizeSeenAtTheOpen) {
    const std::string p = write_file("grows.txt", "0123456789");
    RegularFile file;
    ASSERT_TRUE(file.open(p).is_ok());
    std::ofstream(p, std::ios::binary | std::ios::app) << "and more";
    EXPECT_EQ(file.size(), 10u);
    EXPECT_EQ(read_all(file, 4), "0123456789");
}

TEST_F(RegularFileTest, LinkToAFileIsFollowed) {
    const std::string target = write_file("target.txt", "linked text");
    const std::string p = link_to("link.txt", target);
    RegularFile file;
    ASSERT_TRUE(file.open(p).is_ok());
    EXPECT_EQ(file.size(), 11u);
    EXPECT_EQ(read_all(file, 64), "linked text");
}

TEST_F(RegularFileTest, MissingFileIsAnError) {
    const std::string p = path("missing.txt");
    RegularFile file;
    Status opened = file.open(p);
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message, "Could not read " + p + ": " + g_strerror(ENOENT));
    EXPECT_EQ(file.size(), 0u);
    EXPECT_EQ(read_all(file, 16), "");
}

TEST_F(RegularFileTest, FolderIsRefused) {
    RegularFile file;
    Status opened = file.open(folder_);
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message, "Could not read " + folder_ + ": " + g_strerror(EISDIR));
    EXPECT_EQ(read_all(file, 16), "");
}

TEST_F(RegularFileTest, FifoIsRefusedWithoutWaiting) {
    const std::string p = fifo("pipe");
    RegularFile file;
    alarm(kHangSeconds);
    Status opened = file.open(p);
    alarm(0);
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message, "Could not read " + p + ": Not a regular file");
    EXPECT_EQ(read_all(file, 16), "");
}

TEST_F(RegularFileTest, LinkToADeviceIsRefused) {
    const std::string p = link_to("zero", "/dev/zero");
    RegularFile file;
    Status opened = file.open(p);
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message, "Could not read " + p + ": Not a regular file");
    EXPECT_EQ(file.size(), 0u);
    EXPECT_EQ(read_all(file, 16), "");
}

TEST_F(RegularFileTest, NoFileStaysOpen) {
    const std::string text = write_file("text.txt", "some text");
    const std::string pipe = fifo("pipe");
    const std::string zero = link_to("zero", "/dev/zero");
    const int before = open_files();
    ASSERT_GT(before, 0);
    {
        RegularFile file;
        ASSERT_TRUE(file.open(text).is_ok());
        EXPECT_EQ(open_files(), before + 1);
    }
    EXPECT_EQ(open_files(), before);
    alarm(kHangSeconds);
    for (const std::string& refused : {pipe, zero, folder_}) {
        RegularFile file;
        EXPECT_FALSE(file.open(refused).is_ok());
        EXPECT_EQ(open_files(), before) << refused;
    }
    alarm(0);
}

TEST_F(RegularFileTest, HashOfAFifoIsAnError) {
    const std::string p = fifo("pipe");
    alarm(kHangSeconds);
    Result<FileHash> result = hash_file_blocking(p);
    alarm(0);
    ASSERT_FALSE(result.is_ok());
    EXPECT_EQ(result.error().message, "Could not read " + p + ": Not a regular file");
}

TEST_F(RegularFileTest, HashOfALinkToADeviceIsAnError) {
    const std::string p = link_to("zero", "/dev/zero");
    alarm(kHangSeconds);
    Result<FileHash> result = hash_file_blocking(p);
    alarm(0);
    ASSERT_FALSE(result.is_ok());
    EXPECT_EQ(result.error().message, "Could not read " + p + ": Not a regular file");
}

TEST_F(RegularFileTest, HashCoversEveryByte) {
    const std::string bytes = sample_bytes(200000);
    const std::string p = write_file("b.bin", bytes);
    Result<FileHash> result = hash_file_blocking(p);
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(result.value().size, 200000u);
    EXPECT_EQ(result.value().hash, vermilion::hash_bytes(bytes.data(), bytes.size()));
}

// The time fstat gave at the open, to the microsecond, as GIO gives it for the same file; a later
// change of the file's time does not move it. 1797033600 is 2026-12-12 00:00:00 UTC.
TEST_F(RegularFileTest, KeepsTheModifiedTimeOfTheOpen) {
    const std::string p = write_file("timed.txt", "some text");
    const struct timespec times[2] = {{1797033600, 0}, {1797033600, 123456789}};
    ASSERT_EQ(utimensat(AT_FDCWD, p.c_str(), times, 0), 0);
    RegularFile file;
    EXPECT_EQ(file.mtime_us(), 0);
    ASSERT_TRUE(file.open(p).is_ok());
    EXPECT_EQ(file.mtime_us(), std::int64_t{1797033600123456});

    GFile* location = g_file_new_for_path(p.c_str());
    GFileInfo* info = g_file_query_info(
        location, G_FILE_ATTRIBUTE_TIME_MODIFIED "," G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC,
        G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
    ASSERT_NE(info, nullptr);
    GDateTime* modified = g_file_info_get_modification_date_time(info);
    ASSERT_NE(modified, nullptr);
    EXPECT_EQ(g_date_time_to_unix_usec(modified), file.mtime_us());
    g_date_time_unref(modified);
    g_object_unref(info);
    g_object_unref(location);

    const struct timespec later[2] = {{1797037200, 0}, {1797037200, 0}};
    ASSERT_EQ(utimensat(AT_FDCWD, p.c_str(), later, 0), 0);
    EXPECT_EQ(file.mtime_us(), std::int64_t{1797033600123456});
}

// F8: a FIFO is refused before anything opens it. inotify sees every open of the FIFO; the test's
// own open afterwards shows that the watch works.
TEST_F(RegularFileTest, FifoIsNeverOpened) {
    const std::string p = fifo("watched");
    const int watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    ASSERT_GE(watch, 0);
    ASSERT_GE(inotify_add_watch(watch, p.c_str(), IN_OPEN), 0);
    alignas(struct inotify_event) char events[4096];

    RegularFile file;
    alarm(kHangSeconds);
    Status opened = file.open(p);
    alarm(0);
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message, "Could not read " + p + ": Not a regular file");
    errno = 0;
    EXPECT_EQ(read(watch, events, sizeof events), -1);
    EXPECT_EQ(errno, EAGAIN);

    const int fd = ::open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    close(fd);
    EXPECT_GT(read(watch, events, sizeof events), 0);
    close(watch);
}

// F8: a socket is refused as not a regular file, before any open (which would fail with "No such
// device or address").
TEST_F(RegularFileTest, SocketIsRefusedBeforeItsOpen) {
    const std::string p = path("listening.socket");
    const int listening = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    ASSERT_GE(listening, 0);
    struct sockaddr_un address;
    std::memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    ASSERT_LT(p.size(), sizeof address.sun_path);
    std::memcpy(address.sun_path, p.c_str(), p.size() + 1);
    ASSERT_EQ(bind(listening, reinterpret_cast<struct sockaddr*>(&address), sizeof address), 0);

    RegularFile file;
    Status opened = file.open(p);
    close(listening);
    ASSERT_FALSE(opened.is_ok());
    EXPECT_EQ(opened.error().message, "Could not read " + p + ": Not a regular file");
    EXPECT_EQ(file.mtime_us(), 0);
}

// Somebody writes the file while it is read: what was read may be half old and half new.
TEST_F(RegularFileTest, TellsThatTheFileWasWrittenSinceTheOpen) {
    const std::string p = path("written.txt");
    std::ofstream(p) << "one\ntwo\n";
    RegularFile file;
    EXPECT_TRUE(file.changed_since_open()) << "nothing is open";
    ASSERT_TRUE(file.open(p).is_ok());
    EXPECT_FALSE(file.changed_since_open());
    std::ofstream(p, std::ios::app) << "three\n";
    EXPECT_TRUE(file.changed_since_open());
}

} // namespace
