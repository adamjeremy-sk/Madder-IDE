// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// RegularFile: look before opening, open without waiting, refuse what is not a regular file, read
// up to the size seen.

#include "core/regular_file.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <optional>

#include "core/file_stamp.h"

namespace vermilion {

namespace {

// The error for a path that could not be read: "Could not read PATH: REASON".
Error read_error(const std::string& path, const std::string& reason) {
    return Error{"Could not read " + path + ": " + reason};
}

// The REASON for a file of this type that is not to be read, or nothing for a regular file.
std::optional<std::string> refusal(mode_t mode) {
    if (S_ISREG(mode)) {
        return std::nullopt;
    }
    if (S_ISDIR(mode)) {
        return std::string(g_strerror(EISDIR));
    }
    return std::string(RegularFile::kNotRegularReason);
}

} // namespace

RegularFile::~RegularFile() {
    if (fd_ >= 0) {
        ::close(fd_);
    }
}

// The stat before the open keeps a device's open routine from running; the fstat after it decides,
// since the path may name another file by then.
Status RegularFile::open(const std::string& path) {
    path_ = path;
    struct stat seen;
    if (::stat(path.c_str(), &seen) != 0) {
        return Status::err(read_error(path, g_strerror(errno)));
    }
    if (auto reason = refusal(seen.st_mode); reason.has_value()) {
        return Status::err(read_error(path, *reason));
    }

    int fd = -1;
    while (true) {
        fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
        if (fd >= 0) {
            break;
        }
        if (errno != EINTR) {
            return Status::err(read_error(path, g_strerror(errno)));
        }
    }

    struct stat st;
    if (::fstat(fd, &st) != 0) {
        const std::string reason = g_strerror(errno);
        ::close(fd);
        return Status::err(read_error(path, reason));
    }
    if (auto reason = refusal(st.st_mode); reason.has_value()) {
        ::close(fd);
        return Status::err(read_error(path, *reason));
    }

    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) != 0) {
        const std::string reason = g_strerror(errno);
        ::close(fd);
        return Status::err(read_error(path, reason));
    }

    fd_ = fd;
    size_ = st.st_size > 0 ? static_cast<std::uint64_t>(st.st_size) : 0;
    mtime_us_ = file_time_us(st.st_mtim.tv_sec, st.st_mtim.tv_nsec / 1000);
    done_ = 0;
    return ok_status();
}

Result<std::size_t> RegularFile::read(char* buffer, std::size_t capacity) {
    if (fd_ < 0 || done_ >= size_ || capacity == 0) {
        return Result<std::size_t>::ok(0);
    }
    std::size_t want = capacity;
    if (size_ - done_ < want) {
        want = static_cast<std::size_t>(size_ - done_);
    }
    ssize_t n = -1;
    while (true) {
        n = ::read(fd_, buffer, want);
        if (n >= 0) {
            break;
        }
        if (errno != EINTR) {
            break;
        }
    }
    if (n < 0) {
        return Result<std::size_t>::err(read_error(path_, g_strerror(errno)));
    }
    done_ += static_cast<std::size_t>(n);
    return Result<std::size_t>::ok(static_cast<std::size_t>(n));
}

bool RegularFile::changed_since_open() const {
    struct stat st {};
    return fd_ < 0 || ::fstat(fd_, &st) != 0 || static_cast<std::uint64_t>(st.st_size) != size_ ||
           file_time_us(st.st_mtim.tv_sec, st.st_mtim.tv_nsec / 1000) != mtime_us_;
}

} // namespace vermilion
