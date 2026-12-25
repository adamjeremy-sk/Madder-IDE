// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the guard's tests send (an IDE, a container and calls that pass every check, and the
// descriptors Register carries), and the count of this process's open descriptors, by which they
// show that nothing is left open.

#pragma once

#include <fcntl.h>
#include <gio/gio.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <initializer_list>
#include <string>

#include "project/guard_protocol.h"

namespace guard_test {

inline vermilion::GuardIde sample_ide() {
    vermilion::GuardIde ide;
    ide.pid = 4242;
    ide.version = "0.4.0";
    ide.display = ":0";
    ide.wayland_display = "wayland-0";
    ide.session_type = "wayland";
    ide.desktop = "ubuntu:GNOME";
    ide.config_dir = "/home/ada/.config";
    ide.data_dir = "/home/ada/.local/share";
    ide.cache_dir = "/home/ada/.cache";
    ide.state_dir = "/home/ada/.local/state";
    ide.maps = "55d0c0000000-55d0c0001000 r--p 00000000 08:02 131 /usr/bin/vermilion-ide\n";
    return ide;
}

inline vermilion::GuardContainer sample_container(const std::string& digits = "0f3a7c1e") {
    vermilion::GuardContainer c;
    c.file = "/home/ada/Projects/" + digits + ".madder";
    c.device = 2049;
    c.inode = 1234567;
    c.loop = "/org/freedesktop/UDisks2/block_devices/loop0";
    c.cleartext = "/org/freedesktop/UDisks2/block_devices/dm_2d0";
    c.filesystem = c.cleartext;
    c.mount = "/media/ada/" + digits;
    c.digits = digits;
    c.fs_uuid = digits + "-5b2d-4c1a-9e3f-1234567890ab";
    return c;
}

inline vermilion::GuardCall sample_call(vermilion::GuardMethod method) {
    using vermilion::GuardMethod;
    vermilion::GuardCall call;
    call.method = method;
    call.id = method == GuardMethod::Register || method == GuardMethod::Ping ? "" : "ide-1";
    call.ide = sample_ide();
    call.container = sample_container();
    call.digits = "0f3a7c1e";
    call.running = true;
    call.serial = 7;
    return call;
}

// A list holding copies of `fds`, which the caller unrefs.
inline GUnixFDList* fd_list(std::initializer_list<int> fds) {
    GUnixFDList* list = g_unix_fd_list_new();
    for (const int fd : fds) {
        EXPECT_GE(g_unix_fd_list_append(list, fd, nullptr), 0);
    }
    return list;
}

// A crash pipe and the executable, as Register carries them.
struct RegisterFds {
    RegisterFds() {
        int ends[2] = {-1, -1};
        EXPECT_EQ(::pipe2(ends, O_CLOEXEC), 0);
        read_end = vermilion::GuardFd(ends[0]);
        write_end = vermilion::GuardFd(ends[1]);
    }
    GUnixFDList* list() const { return fd_list({read_end.get(), exe.get()}); }

    vermilion::GuardFd read_end, write_end;
    vermilion::GuardFd exe{::open("/proc/self/exe", O_RDONLY | O_CLOEXEC)};
};

// How many descriptors this process has open, as /proc/self/fd lists them (the one that reads the
// list is counted every time).
inline int open_descriptors() {
    GDir* dir = g_dir_open("/proc/self/fd", 0, nullptr);
    int count = 0;
    while (dir != nullptr && g_dir_read_name(dir) != nullptr) {
        ++count;
    }
    if (dir != nullptr) {
        g_dir_close(dir);
    }
    return count;
}

} // namespace guard_test
