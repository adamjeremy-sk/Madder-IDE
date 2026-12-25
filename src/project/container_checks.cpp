// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The open's checks: the superblock test, the lease, the header and data read again, the mount.

#include "project/container_checks.h"

#include <fcntl.h>
#include <glib.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>

#include "core/mount_table.h"

namespace madder {

namespace {

std::uint32_t little_endian(std::string_view bytes, std::size_t at, std::size_t size) {
    std::uint32_t value = 0;
    for (std::size_t i = size; i > 0; --i) {
        value = (value << 8) | static_cast<unsigned char>(bytes[at + i - 1]);
    }
    return value;
}

// `size` bytes at `offset` of `fd`; the error's message is the system's reason.
Result<std::string> read_at(int fd, std::uint64_t offset, std::size_t size) {
    std::string bytes(size, '\0');
    std::size_t done = 0;
    while (done < size) {
        const ssize_t got =
            ::pread(fd, bytes.data() + done, size - done, static_cast<off_t>(offset + done));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            return Result<std::string>::err(
                {got < 0 ? g_strerror(errno) : "the file is too short"});
        }
        done += static_cast<std::size_t>(got);
    }
    return Result<std::string>::ok(std::move(bytes));
}

// The name of this account, as udisks names its folder under the media folder.
std::string account_name() {
    struct passwd entry {};
    struct passwd* found = nullptr;
    char buffer[4096];
    if (::getpwuid_r(::getuid(), &entry, buffer, sizeof buffer, &found) != 0 || found == nullptr) {
        return "";
    }
    return found->pw_name;
}

// Whether udisks mounted at `mount_point` = WANT followed by a number because WANT is a folder
// that nothing is mounted on: one left behind by a power cut (24.04).
bool is_leftover(const std::string& mount_point, const std::string& want,
                 const std::vector<vermilion::MountEntry>& table) {
    if (mount_point.size() <= want.size() || mount_point.compare(0, want.size(), want) != 0) {
        return false;
    }
    const std::string number = mount_point.substr(want.size());
    struct stat info {};
    return std::all_of(number.begin(), number.end(), [](char c) { return g_ascii_isdigit(c); }) &&
           ::lstat(want.c_str(), &info) == 0 && S_ISDIR(info.st_mode) &&
           !vermilion::mount_at(table, want);
}

Status refuse(std::string reason) {
    return Status::err({std::move(reason)});
}

} // namespace

bool looks_like_plain_ext4(std::string_view superblock) {
    return superblock.size() >= kSuperblockBytes && little_endian(superblock, 56, 2) == 0xEF53 &&
           little_endian(superblock, 24, 4) <= 6 && little_endian(superblock, 76, 4) <= 1 &&
           little_endian(superblock, 40, 4) != 0 && little_endian(superblock, 32, 4) != 0;
}

FileLease::FileLease(FileLease&& other) noexcept : fd_(other.fd_) {
    other.fd_ = -1;
}

FileLease::~FileLease() {
    if (fd_ >= 0) {
        ::fcntl(fd_, F_SETLEASE, F_UNLCK);
        ::fcntl(fd_, F_SETSIG, 0);
    }
}

Result<FileLease> FileLease::take(int fd) {
    // No other account may hold write through the file's permissions: its access ACL goes (none,
    // or a file system without ACLs, is fine), then its mode is 0600. FAT and exFAT refuse a mode
    // that changes the read bits their mount gives every file: there the mode must only keep
    // others from writing.
    if (::fremovexattr(fd, "system.posix_acl_access") != 0 && errno != ENODATA &&
        errno != EOPNOTSUPP) {
        return Result<FileLease>::err({kOthersMayWriteReason});
    }
    const int changed = ::fchmod(fd, 0600);
    static_cast<void>(changed);
    struct stat st {};
    if (::fstat(fd, &st) != 0 || (st.st_mode & 022) != 0) {
        return Result<FileLease>::err({kOthersMayWriteReason});
    }
    // Taking a lease makes this process the file's owner, whom a break signals. Until the owner is
    // cleared, that signal is SIGURG, which does nothing unless a program asks for it.
    ::fcntl(fd, F_SETSIG, SIGURG);
    if (::fcntl(fd, F_SETLEASE, F_WRLCK) != 0) {
        const int error = errno;
        ::fcntl(fd, F_SETSIG, 0);
        return Result<FileLease>::err({error == EAGAIN ? kOtherProgramReason : kNoLeaseReason});
    }
    ::fcntl(fd, F_SETOWN, 0);
    return Result<FileLease>::ok(FileLease(fd));
}

bool FileLease::broken() const {
    return held() && ::fcntl(fd_, F_GETLEASE) != F_WRLCK;
}

Result<std::string> read_header_bytes(int fd) {
    return read_at(fd, 0, kLuksHeaderBytes);
}

Status check_unchanged(int fd, std::string_view header) {
    const Result<std::string> now = read_at(fd, 0, kLuksHeaderBytes);
    if (!now) {
        return Status::err(now.error());
    }
    if (now.value() != header) {
        return refuse(kHeaderChangedReason);
    }
    const Result<std::string> superblock = read_at(fd, kSuperblockOffset, kSuperblockBytes);
    if (!superblock) {
        return Status::err(superblock.error());
    }
    if (looks_like_plain_ext4(superblock.value())) {
        return refuse(kPlainDataReason);
    }
    return ok_status();
}

std::string leftover_folder_command(const std::string& folder) {
    const bool plain = std::all_of(folder.begin(), folder.end(), [](char c) {
        return g_ascii_isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-';
    });
    if (plain) {
        return "sudo rmdir " + folder;
    }
    g_autofree char* quoted = g_shell_quote(folder.c_str());
    return std::string("sudo rmdir ") + quoted;
}

Status check_mount(const std::string& mount_point, const std::string& digits, dev_t device,
                   const MountPlaces& places, std::string_view table) {
    const Result<std::vector<vermilion::MountEntry>> mounts = vermilion::parse_mount_table(table);
    if (!mounts) {
        return Status::err(mounts.error());
    }
    const std::string user = places.user.empty() ? account_name() : places.user;
    bool expected = false;
    for (const std::string& base : places.bases) {
        const std::string want = base + "/" + user + "/" + digits;
        expected = expected || mount_point == want;
        if (is_leftover(mount_point, want, mounts.value())) {
            return refuse("an empty folder left by an earlier session is in its place; remove it "
                          "with this command, then open the project again: " +
                          leftover_folder_command(want));
        }
    }
    if (!expected) {
        return refuse("it was mounted at " + mount_point + ", not where Madder expects it");
    }
    const std::optional<vermilion::MountEntry> entry =
        vermilion::mount_at(mounts.value(), mount_point);
    if (!entry || makedev(entry->dev_major, entry->dev_minor) != device || entry->root != "/") {
        return refuse(kMountReason);
    }
    if (entry->fstype != "ext4") {
        return refuse(kNotExt4Reason);
    }
    const auto& super = entry->super_options;
    if (!vermilion::has_mount_options(*entry, {"rw", "nosuid", "nodev"}) ||
        std::find(super.begin(), super.end(), "rw") == super.end()) {
        return refuse(kMountReason);
    }
    return ok_status();
}

Result<std::string> read_mount_table() {
    g_autofree char* text = nullptr;
    gsize length = 0;
    if (!g_file_get_contents("/proc/self/mountinfo", &text, &length, nullptr)) {
        return Result<std::string>::err({vermilion::kMountTableReason});
    }
    return Result<std::string>::ok(std::string(text, length));
}

} // namespace madder
