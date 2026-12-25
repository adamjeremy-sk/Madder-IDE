// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The file system under a container: the allowlist of local disks, FAT's limit and the free room,
// and btrfs's no-copy-on-write flag.

#include "project/container_file_system.h"

#include <glib.h>
#include <linux/fs.h>
#include <linux/magic.h>
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#include <sys/vfs.h>

#include <cerrno>
#include <utility>

#include "core/mount_table.h"

namespace madder {

namespace {

// Neither is in <linux/magic.h>: OpenZFS's ZFS_SUPER_MAGIC (include/sys/fs/zfs.h), and the value
// ntfs3 sets in its super.c ("ntfs").
constexpr std::uint32_t kZfsMagic = 0x2fc12fc1;
constexpr std::uint32_t kNtfs3Magic = 0x7366746e;

// FAT holds 4 GiB - 1 at most.
constexpr std::uint64_t kFatMostBytes = 0xffffffffULL;

} // namespace

bool is_local_file_system(std::uint32_t type) {
    switch (type) {
    case EXT4_SUPER_MAGIC: // also ext2 and ext3
    case XFS_SUPER_MAGIC:
    case BTRFS_SUPER_MAGIC:
    case F2FS_SUPER_MAGIC:
    case kZfsMagic:
    case MSDOS_SUPER_MAGIC: // FAT, vfat
    case EXFAT_SUPER_MAGIC:
    case kNtfs3Magic:
        return true;
    default:
        return false;
    }
}

bool is_local_file_system_name(std::string_view name) {
    for (const char* local : {"ext2", "ext3", "ext4", "xfs", "btrfs", "f2fs", "zfs", "vfat",
                              "msdos", "exfat", "ntfs3"}) {
        if (name == local) {
            return true;
        }
    }
    return false;
}

Result<FileSystemType> file_system_of(int fd) {
    struct statfs fs {};
    if (::fstatfs(fd, &fs) != 0) {
        return Result<FileSystemType>::err({g_strerror(errno)});
    }
    Result<std::string> name = vermilion::mount_type_of(fd);
    if (!name) {
        return Result<FileSystemType>::err(name.error());
    }
    return Result<FileSystemType>::ok(
        {static_cast<std::uint32_t>(fs.f_type), std::move(name).value()});
}

bool disk_has_room(std::uint64_t free_bytes, std::uint64_t new_bytes, std::uint64_t size) {
    return free_bytes >= new_bytes && free_bytes - new_bytes >= size / 100;
}

std::string file_system_fault(int fd, FileSystemCall file_system, std::uint64_t new_bytes,
                              std::uint64_t size) {
    const Result<FileSystemType> type = file_system(fd);
    if (!type) {
        return type.error().message;
    }
    if (!is_local_file_system(type.value().magic) ||
        !is_local_file_system_name(type.value().name)) {
        return kNotLocalReason;
    }
    if (size == 0) {
        return {};
    }
    if (type.value().magic == MSDOS_SUPER_MAGIC && size > kFatMostBytes) {
        return kFatSizeReason;
    }
    struct statvfs vfs {};
    if (::fstatvfs(fd, &vfs) != 0) {
        return g_strerror(errno);
    }
    const std::uint64_t free_bytes = static_cast<std::uint64_t>(vfs.f_bavail) * vfs.f_frsize;
    return disk_has_room(free_bytes, new_bytes, size) ? std::string() : kNoRoomReason;
}

std::string write_in_place(int fd, FileSystemCall file_system) {
    const Result<FileSystemType> type = file_system(fd);
    if (!type) {
        return type.error().message;
    }
    if (type.value().magic != BTRFS_SUPER_MAGIC) {
        return {};
    }
    int flags = 0;
    if (::ioctl(fd, FS_IOC_GETFLAGS, &flags) != 0) {
        return kNoCowReason;
    }
    flags |= FS_NOCOW_FL;
    if (::ioctl(fd, FS_IOC_SETFLAGS, &flags) != 0 || ::ioctl(fd, FS_IOC_GETFLAGS, &flags) != 0 ||
        (flags & FS_NOCOW_FL) == 0) {
        return kNoCowReason;
    }
    return {};
}

} // namespace madder
