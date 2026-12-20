// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The container file's part name while it is made: the name given at the end, and what stopped
// makes left behind removed.

#include <dirent.h>
#include <fcntl.h>
#include <glib.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <ctime>
#include <string>

#include "project/container_file.h"
#include "project/container_name.h"

namespace vermilion {

void remove_leftover_parts(int folder) {
    const int listed = ::dup(folder);
    DIR* dir = listed >= 0 ? ::fdopendir(listed) : nullptr;
    if (dir == nullptr) {
        if (listed >= 0) {
            ::close(listed);
        }
        return;
    }
    const std::time_t now = std::time(nullptr);
    while (const dirent* entry = ::readdir(dir)) {
        struct stat st {};
        if (is_container_part_name(entry->d_name) &&
            ::fstatat(folder, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISREG(st.st_mode) && st.st_uid == ::getuid() &&
            now - st.st_mtime >= kPartLeftoverSeconds) {
            ::unlinkat(folder, entry->d_name, 0);
        }
    }
    ::closedir(dir);
}

Status ContainerFile::give_name(const std::string& name) {
    g_autofree char* folder = g_path_get_dirname(path_.c_str());
    const std::string part = container_part_name(name);
    const int dir = ::open(folder, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) {
        return Status::err({g_strerror(errno)});
    }
    // Never over a file that took the name meanwhile; a file system without the flag (OpenZFS
    // before 2.2) is asked first whether the name is free.
    struct stat st {};
    int renamed = ::renameat2(dir, part.c_str(), dir, name.c_str(), RENAME_NOREPLACE);
    if (renamed != 0 && errno == EINVAL) {
        if (::fstatat(dir, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0) {
            errno = EEXIST;
        } else {
            renamed = ::renameat(dir, part.c_str(), dir, name.c_str());
        }
    }
    const int error = errno;
    struct stat mine {};
    const bool same = renamed == 0 && ::fstatat(dir, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 &&
                      ::fstat(fd_, &mine) == 0 && st.st_dev == mine.st_dev &&
                      st.st_ino == mine.st_ino;
    ::close(dir);
    if (renamed != 0) {
        return Status::err({g_strerror(error)});
    }
    if (!same) {
        return Status::err({kNotThisFileReason});
    }
    path_ = std::string(folder) + "/" + name;
    return ok_status();
}

} // namespace vermilion
