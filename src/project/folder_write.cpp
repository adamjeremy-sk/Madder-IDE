// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Files of an open folder written through a temporary file, and old ones renamed out of the way.

#include "project/folder_write.h"

#include <fcntl.h>
#include <glib.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <optional>
#include <string>

namespace vermilion {

namespace {

// "Could not rename PATH: REASON".
Error rename_error(const std::string& path, const std::string& reason) {
    return Error{"Could not rename " + path + ": " + reason};
}

// The 8 letters and digits of a temporary name, each drawn from a range g_random_int_range gives.
std::string temp_tail() {
    constexpr const char* kLetters = "abcdefghijklmnopqrstuvwxyz";
    constexpr const char* kDigits = "0123456789";
    std::string tail;
    tail.reserve(8);
    for (int i = 0; i < 8; ++i) {
        const bool letter = g_random_int_range(0, 36) < 26;
        tail += letter ? kLetters[g_random_int_range(0, 26)] : kDigits[g_random_int_range(0, 10)];
    }
    return tail;
}

// Writes every byte of `bytes` to the descriptor; it goes on after EINTR. The bare reason when it
// fails, or nothing when it did.
std::optional<std::string> write_all(int fd, const std::string& bytes) {
    const char* data = bytes.data();
    std::size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t n = ::write(fd, data + done, bytes.size() - done);
        if (n >= 0) {
            done += static_cast<std::size_t>(n);
            continue;
        }
        if (errno != EINTR) {
            return g_strerror(errno);
        }
    }
    return std::nullopt;
}

// A temporary file made beside `name`: its name when it is whole, else the first failure's reason.
struct Temp {
    bool ok = false;
    std::string name;   // with ok
    std::string reason; // without ok
};

// Makes a temporary file beside `name` holding `bytes`, and gives its name; the first failure's
// reason is kept, and the file removed when anything after the open fails.
Temp make_temp(int folder, const std::string& name, const std::string& bytes, mode_t mode) {
    for (int tries = 0; tries < 100; ++tries) {
        const std::string temp = "." + name + "." + temp_tail();
        const int fd = ::openat(folder, temp.c_str(),
                                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
        if (fd < 0) {
            if (errno == EEXIST || errno == EINTR) {
                continue;
            }
            return Temp{false, {}, g_strerror(errno)};
        }
        auto failed = write_all(fd, bytes);
        if (!failed.has_value() && ::fsync(fd) != 0) {
            failed = g_strerror(errno);
        }
        if (::close(fd) != 0 && !failed.has_value()) {
            failed = g_strerror(errno);
        }
        if (!failed.has_value()) {
            return Temp{true, temp, {}};
        }
        ::unlinkat(folder, temp.c_str(), 0);
        return Temp{false, {}, *failed};
    }
    return Temp{false, {}, g_strerror(EEXIST)};
}

// Renames `from` onto `to`, which nothing may have; 0 on success, else the errno to report. A file
// system without RENAME_NOREPLACE falls back to a look and renameat.
int rename_new_errno(int folder, const std::string& from, const std::string& to) {
    if (::renameat2(folder, from.c_str(), folder, to.c_str(), RENAME_NOREPLACE) == 0) {
        return 0;
    }
    if (errno != EINVAL) {
        return errno;
    }
    struct stat seen;
    if (::fstatat(folder, to.c_str(), &seen, AT_SYMLINK_NOFOLLOW) == 0) {
        return EEXIST;
    }
    if (::renameat(folder, from.c_str(), folder, to.c_str()) != 0) {
        return errno;
    }
    return 0;
}

// Flushes the folder; its result is ignored, since the files are in place already.
void flush_folder(int folder) {
    ::fsync(folder);
}

} // namespace

Error folder_write_error(const std::string& path, const std::string& reason) {
    return Error{"Could not write " + path + ": " + reason};
}

Status write_folder_file(int folder, const std::string& name, const std::string& path,
                         const std::string& bytes, FolderWrite how) {
    const mode_t mode = how == FolderWrite::Personal ? 0600 : 0666;
    const Temp temp = make_temp(folder, name, bytes, mode);
    if (!temp.ok) {
        return Status::err(folder_write_error(path, temp.reason));
    }
    int rc = 0;
    if (how == FolderWrite::NewOnly) {
        rc = rename_new_errno(folder, temp.name, name);
    } else {
        if (::renameat(folder, temp.name.c_str(), folder, name.c_str()) != 0) {
            rc = errno;
        }
    }
    if (rc != 0) {
        ::unlinkat(folder, temp.name.c_str(), 0);
        return Status::err(folder_write_error(path, g_strerror(rc)));
    }
    flush_folder(folder);
    return ok_status();
}

Status replace_folder_file(int folder, const std::string& name, const std::string& path,
                           const std::string& bytes, const std::string& aside) {
    struct stat seen;
    if (::fstatat(folder, name.c_str(), &seen, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno == ENOENT) {
            return write_folder_file(folder, name, path, bytes, FolderWrite::Personal);
        }
        return Status::err(folder_write_error(path, g_strerror(errno)));
    }

    const Temp temp = make_temp(folder, name, bytes, 0600);
    if (!temp.ok) {
        return Status::err(folder_write_error(path, temp.reason));
    }
    if (::renameat2(folder, temp.name.c_str(), folder, name.c_str(), RENAME_EXCHANGE) == 0) {
        // The temporary name holds the old one now. With no name left for it the two change back;
        // when even that fails the old one stays where it is, never removed.
        const Status kept = move_aside(folder, temp.name, path, aside);
        if (!kept.is_ok() &&
            ::renameat2(folder, temp.name.c_str(), folder, name.c_str(), RENAME_EXCHANGE) == 0) {
            ::unlinkat(folder, temp.name.c_str(), 0);
        }
        flush_folder(folder);
        return kept;
    }
    Status moved = move_aside(folder, name, path, aside);
    if (moved.is_ok()) {
        const int rc = rename_new_errno(folder, temp.name, name);
        if (rc != 0) {
            moved = Status::err(rename_error(path, g_strerror(rc)));
        }
    }
    ::unlinkat(folder, temp.name.c_str(), 0);
    if (!moved.is_ok()) {
        return moved;
    }
    flush_folder(folder);
    return ok_status();
}

Status move_aside(int folder, const std::string& name, const std::string& path,
                  const std::string& to) {
    if (::renameat(folder, name.c_str(), folder, to.c_str()) == 0) {
        return ok_status();
    }
    // A folder is in the way when one of the two is a folder and the other is not, or is not empty.
    int error = errno;
    if (error == EISDIR || error == ENOTDIR || error == ENOTEMPTY || error == EEXIST) {
        for (int i = 1; i <= 99; ++i) {
            error = rename_new_errno(folder, name, to + "." + std::to_string(i));
            if (error == 0) {
                return ok_status();
            }
        }
    }
    return Status::err(rename_error(path, g_strerror(error)));
}

} // namespace vermilion
