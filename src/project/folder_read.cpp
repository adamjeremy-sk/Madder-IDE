// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A file of an open folder looked at before and after the open, and read up to the size it had.

#include "project/folder_read.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <optional>
#include <string>

#include "core/regular_file.h"
#include "core/translate.h"
#include "project/xml_messages.h"

namespace madder {

namespace {

// The Refused result for a path and a reason: "Could not read PATH: REASON".
FolderBytes refused(const std::string& path, const std::string& reason) {
    FolderBytes out;
    out.state = FolderRead::Refused;
    out.message = xml_read_message(path, reason);
    return out;
}

// The reason a file of this type is not read, empty for a regular file.
std::optional<std::string> not_readable(mode_t mode) {
    if (S_ISREG(mode)) {
        return std::nullopt;
    }
    if (S_ISLNK(mode)) {
        return std::string(kLinkReason);
    }
    if (S_ISDIR(mode)) {
        return std::string(g_strerror(EISDIR));
    }
    return std::string(vermilion::tr(vermilion::RegularFile::kNotRegularReason));
}

// The open, made again on EINTR; the descriptor, or nothing when it fails.
std::optional<int> open_file(int folder, const std::string& name) {
    while (true) {
        const int fd = ::openat(folder, name.c_str(),
                                O_RDONLY | O_NOFOLLOW | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            return fd;
        }
        if (errno != EINTR) {
            return std::nullopt;
        }
    }
}

// Reads the bytes up to `size` into `out`; it goes on after EINTR, and a read of 0 ends it. The
// system's reason when a read fails, or nothing.
std::optional<std::string> read_bytes(int fd, std::size_t size, std::string& out) {
    out.reserve(size);
    char buf[4096];
    while (out.size() < size) {
        const ssize_t n = ::read(fd, buf, std::min(size - out.size(), sizeof(buf)));
        if (n > 0) {
            out.append(buf, static_cast<std::size_t>(n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            return g_strerror(errno);
        }
    }
    return std::nullopt;
}

// The time of a struct timespec in microseconds, its seconds first held between -9,000,000,000,000
// and 9,000,000,000,000, since a file from an archive can carry a time whose microseconds overflow.
std::int64_t time_us(const struct timespec& t) {
    constexpr std::int64_t kLimit = 9000000000000;
    const std::int64_t seconds =
        std::clamp<std::int64_t>(static_cast<std::int64_t>(t.tv_sec), -kLimit, kLimit);
    return seconds * 1000000 + static_cast<std::int64_t>(t.tv_nsec) / 1000;
}

} // namespace

FolderBytes read_folder_file(int folder, const std::string& name, const std::string& path,
                             std::size_t max_bytes) {
    struct stat seen;
    if (::fstatat(folder, name.c_str(), &seen, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno == ENOENT) {
            return FolderBytes{};
        }
        return refused(path, g_strerror(errno));
    }
    if (auto reason = not_readable(seen.st_mode); reason.has_value()) {
        return refused(path, *reason);
    }

    auto opened = open_file(folder, name);
    if (!opened.has_value()) {
        const std::string reason = g_strerror(errno);
        return refused(path, reason);
    }
    const int fd = *opened;

    struct stat st;
    if (::fstat(fd, &st) != 0) {
        const std::string reason = g_strerror(errno);
        ::close(fd);
        return refused(path, reason);
    }
    if (auto reason = not_readable(st.st_mode); reason.has_value()) {
        ::close(fd);
        return refused(path, *reason);
    }
    if (static_cast<std::size_t>(st.st_size) > max_bytes) {
        ::close(fd);
        return refused(path, xml_too_large_reason(max_bytes));
    }

    FolderBytes out;
    const auto failed = read_bytes(fd, static_cast<std::size_t>(st.st_size), out.bytes);
    ::close(fd);
    if (failed.has_value()) {
        return refused(path, *failed);
    }
    out.state = FolderRead::Read;
    out.mtime_us = time_us(st.st_mtim);
    return out;
}

} // namespace madder
