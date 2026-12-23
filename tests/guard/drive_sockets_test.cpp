// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of bound_sockets(): sockets this test binds found by the device of their file, also once
// the file is removed, and only for that device.

#include "apps/vermilion-guard/drive_sockets.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>

#include "project/guard_protocol.h"
#include "test_children.h"

namespace {

using vermilion::bound_sockets;
using vermilion::GuardFd;

class DriveSocketsTest : public guard_test::ChildrenTest {
protected:
    // A local socket bound to `path` (or not bound, when empty); its inode in `inode`.
    GuardFd bound_to(const std::string& path, std::uint64_t& inode) {
        GuardFd socket(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        g_strlcpy(address.sun_path, path.c_str(), sizeof address.sun_path);
        struct stat info {};
        EXPECT_GE(socket.get(), 0);
        EXPECT_TRUE(path.empty() || ::bind(socket.get(), reinterpret_cast<sockaddr*>(&address),
                                           sizeof address) == 0)
            << path;
        EXPECT_EQ(::fstat(socket.get(), &info), 0);
        inode = info.st_ino;
        return socket;
    }

    // Whether bound_sockets(`devices`) lists `inode`.
    bool listed(const std::vector<dev_t>& devices, std::uint64_t inode) {
        const auto sockets = bound_sockets(devices);
        EXPECT_TRUE(sockets) << sockets.error().message;
        return sockets && std::binary_search(sockets.value().begin(), sockets.value().end(), inode);
    }
};

TEST_F(DriveSocketsTest, FindsASocketBoundOnTheDriveAlsoOnceItsFileIsRemoved) {
    if (const auto sockets = bound_sockets({device_}); !sockets) {
        GTEST_SKIP() << sockets.error().message;
    }
    std::uint64_t inode = 0;
    std::uint64_t unbound_inode = 0;
    const GuardFd socket = bound_to(at("socket"), inode);
    const GuardFd unbound = bound_to("", unbound_inode);
    EXPECT_TRUE(listed({device_}, inode));
    EXPECT_FALSE(listed({device_}, unbound_inode));
    ASSERT_EQ(::unlink(at("socket").c_str()), 0);
    EXPECT_TRUE(listed({device_}, inode));
    EXPECT_TRUE(listed({makedev(0, 4095), device_}, inode));
    EXPECT_FALSE(listed({makedev(0, 4095)}, inode));
}

TEST_F(DriveSocketsTest, NamesTheDeviceOfEachSocketsFile) {
    if (const auto sockets = bound_sockets({device_}); !sockets) {
        GTEST_SKIP() << sockets.error().message;
    }
    // A folder of the temporary folder, which is often on a disk: a device with a major number
    // other than 0, which the kernel gives in a form of its own.
    std::string other = std::string(g_get_tmp_dir()) + "/vermilion-sockets-XXXXXX";
    ASSERT_NE(g_mkdtemp(other.data()), nullptr);
    struct stat folder {};
    ASSERT_EQ(::stat(other.c_str(), &folder), 0);
    std::uint64_t here = 0;
    std::uint64_t there = 0;
    const GuardFd socket = bound_to(at("socket"), here);
    const GuardFd elsewhere = bound_to(other + "/socket", there);
    const bool apart = folder.st_dev != device_;
    EXPECT_TRUE(listed({folder.st_dev}, there));
    EXPECT_EQ(listed({folder.st_dev}, here), !apart);
    EXPECT_EQ(listed({device_}, there), !apart);
    std::error_code ignored;
    std::filesystem::remove_all(other, ignored);
}

} // namespace
