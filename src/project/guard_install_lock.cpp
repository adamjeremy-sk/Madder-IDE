// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The install's lock: a file in the runtime folder locked with flock, waited for in short steps.

#include "project/guard_install_lock.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/file.h>
#include <unistd.h>

#include <string>

#include "project/madder_program.h"

namespace madder {

std::string guard_install_lock_path() {
    // Unset, empty or not absolute is as unset (the XDG Base Directory specification); then GLib's
    // own choice, without g_get_user_runtime_dir(), which makes the cache folder when it
    // falls back to it (S2-O1): only the lock makes folders.
    const char* runtime = g_getenv("XDG_RUNTIME_DIR");
    const std::string folder =
        runtime != nullptr && runtime[0] == '/' ? runtime : g_get_user_cache_dir();
    return folder + "/" + kMadderFolder + "/guard-install.lock";
}

GuardInstallLock::GuardInstallLock(const std::string& path, int wait_ms) {
    g_autofree char* folder = g_path_get_dirname(path.c_str());
    if (g_mkdir_with_parents(folder, 0700) != 0) {
        return;
    }
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return;
    }
    const gint64 end = g_get_monotonic_time() + gint64{wait_ms} * 1000;
    while (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (g_get_monotonic_time() >= end) {
            ::close(fd);
            return;
        }
        g_usleep(50 * 1000);
    }
    fd_ = fd;
}

GuardInstallLock::~GuardInstallLock() {
    if (fd_ >= 0) {
        ::close(fd_);
    }
}

} // namespace madder
