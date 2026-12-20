// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The header area read and written through descriptors, and its backup file looked at, made and
// renamed relative to the container's folder alone.

#include "project/header_backup.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <utility>

#include "project/container_checks.h"

namespace vermilion {

namespace {

constexpr std::string_view kBackupSuffix = ".header";
constexpr std::string_view kPartSuffix = ".part";
constexpr std::uint64_t kAreaChunkBytes = 1048576;

Status system_error() {
    return Status::err({g_strerror(errno)});
}

// Writes all `size` bytes of `data` at `offset` of `fd`; false with errno set when a write fails.
bool write_at(int fd, const char* data, std::size_t size, std::uint64_t offset) {
    while (size > 0) {
        const ssize_t n = ::pwrite(fd, data, size, static_cast<off_t>(offset));
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            errno = n == 0 ? EIO : errno;
            return false;
        }
        data += n;
        size -= static_cast<std::size_t>(n);
        offset += static_cast<std::uint64_t>(n);
    }
    return true;
}

// Whether `st` is a backup as Vermilion writes it, `owner`'s.
bool is_backup_file(const struct stat& st, uid_t owner) {
    return S_ISREG(st.st_mode) && st.st_uid == owner && (st.st_mode & 07777) == 0600 &&
           static_cast<std::uint64_t>(st.st_size) == kHeaderAreaBytes;
}

} // namespace

std::string header_backup_name(std::string_view container_name) {
    return "." + std::string(container_name) + std::string(kBackupSuffix);
}

std::string header_backup_part_name(std::string_view container_name) {
    return header_backup_name(container_name) + std::string(kPartSuffix);
}

Result<std::string> read_header_area(int fd) {
    std::string area(kHeaderAreaBytes, '\0');
    std::size_t done = 0;
    while (done < area.size()) {
        const ssize_t got =
            ::pread(fd, area.data() + done, area.size() - done, static_cast<off_t>(done));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            return Result<std::string>::err(
                {got < 0 ? g_strerror(errno) : "the file is too short"});
        }
        done += static_cast<std::size_t>(got);
    }
    return Result<std::string>::ok(std::move(area));
}

Status write_header_area(int fd, std::string_view area, const AreaCut& cut) {
    std::uint64_t done = 0;
    while (done < area.size()) {
        const auto size = static_cast<std::size_t>(std::min(kAreaChunkBytes, area.size() - done));
        if (!write_at(fd, area.data() + done, size, done)) {
            return system_error();
        }
        done += size;
        if (cut && cut(done)) {
            return Status::err({kStoppedAtCutReason});
        }
    }
    if (::fdatasync(fd) != 0) {
        return system_error();
    }
    const Result<std::string> back = read_header_area(fd);
    if (!back) {
        return Status::err(back.error());
    }
    if (back.value() != area) {
        return Status::err({kHeaderChangedReason});
    }
    return ok_status();
}

std::optional<std::string> read_header_backup(int folder, std::string_view container_name,
                                              uid_t owner) {
    const std::string name = header_backup_name(container_name);
    struct stat seen {};
    if (::fstatat(folder, name.c_str(), &seen, AT_SYMLINK_NOFOLLOW) != 0 ||
        !is_backup_file(seen, owner)) {
        return std::nullopt;
    }
    const int fd =
        ::openat(folder, name.c_str(), O_RDONLY | O_NOFOLLOW | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return std::nullopt;
    }
    struct stat opened {};
    const bool same = ::fstat(fd, &opened) == 0 && opened.st_dev == seen.st_dev &&
                      opened.st_ino == seen.st_ino && is_backup_file(opened, owner);
    Result<std::string> area =
        same ? read_header_area(fd) : Result<std::string>::err({"not the file looked at"});
    ::close(fd);
    if (!area) {
        return std::nullopt;
    }
    return std::move(area).value();
}

HeaderBackupPart::HeaderBackupPart(int folder, std::string container_name, int fd)
    : folder_(folder), container_name_(std::move(container_name)),
      name_(header_backup_part_name(container_name_)), fd_(fd) {}

HeaderBackupPart::HeaderBackupPart(HeaderBackupPart&& other) noexcept
    : folder_(other.folder_), container_name_(std::move(other.container_name_)),
      name_(std::exchange(other.name_, std::string())), fd_(std::exchange(other.fd_, -1)) {}

HeaderBackupPart::~HeaderBackupPart() {
    // Only the file this object made: whatever has its name after a rename by someone else stays.
    struct stat mine {};
    struct stat named {};
    if (fd_ >= 0 && !name_.empty() && ::fstat(fd_, &mine) == 0 &&
        ::fstatat(folder_, name_.c_str(), &named, AT_SYMLINK_NOFOLLOW) == 0 &&
        mine.st_dev == named.st_dev && mine.st_ino == named.st_ino) {
        ::unlinkat(folder_, name_.c_str(), 0);
    }
    if (fd_ >= 0) {
        ::close(fd_);
    }
}

Result<HeaderBackupPart> HeaderBackupPart::make(int folder, std::string_view container_name,
                                                std::string_view area) {
    using Made = Result<HeaderBackupPart>;
    if (area.size() != kHeaderAreaBytes) {
        return Made::err({"the header area is cut short"});
    }
    const std::string part = header_backup_part_name(container_name);
    ::unlinkat(folder, part.c_str(), 0); // a crash's leftover, or nothing
    const int fd =
        ::openat(folder, part.c_str(), O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return Made::err({g_strerror(errno)});
    }
    HeaderBackupPart made(folder, std::string(container_name), fd);
    // The umask may have taken bits from 0600; a backup is read only with exactly 0600.
    if (::fchmod(fd, 0600) != 0 || !write_at(fd, area.data(), area.size(), 0)) {
        return Made::err({g_strerror(errno)});
    }
    return Made::ok(std::move(made));
}

Status HeaderBackupPart::commit() {
    if (::fsync(fd_) != 0) {
        return system_error();
    }
    const std::string backup = header_backup_name(container_name_);
    if (::renameat(folder_, name_.c_str(), folder_, backup.c_str()) != 0) {
        return system_error();
    }
    name_.clear();
    // The folder synced, so that the rename outlasts a power cut. Its failure fails nothing: a
    // rename lost to a power cut leaves the older backup, or none, and the next open writes it
    // again from the container, which is written only after this rename and so is never older.
    const int synced = ::fsync(folder_);
    static_cast<void>(synced);
    return ok_status();
}

Status write_header_backup(int folder, std::string_view container_name, std::string_view area) {
    Result<HeaderBackupPart> part = HeaderBackupPart::make(folder, container_name, area);
    if (!part) {
        return Status::err(part.error());
    }
    return part.value().commit();
}

} // namespace vermilion
