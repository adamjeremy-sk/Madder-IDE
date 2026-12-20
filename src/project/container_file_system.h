// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The file system under an encrypted project's container: only this computer's own disks, by
// statfs() and by the kernel's mount table; FAT's limit and the free room; and btrfs made to write
// the file in place. On btrfs the new file is made no-copy-on-write before its first byte is
// written (review 2, finding 7), so the fill reserves its blocks and cryptsetup overwrites an old
// key slot in place. ZFS cannot do this: every write there goes to new blocks, so a disk that fills
// up later shows as write errors inside the project, and an overwritten key slot (an old password)
// can stay in freed blocks or a snapshot. The manual says so.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/result.h"

namespace vermilion {

// REASONs of "Could not make PATH: REASON" (or open, or grow).
inline constexpr const char* kNotLocalReason =
    "an encrypted project must be on this computer's own disk";
inline constexpr const char* kNoRoomReason = "its disk does not have enough free space";
inline constexpr const char* kFatSizeReason =
    "its drive uses FAT, which cannot hold a file of 4 GB or more";
inline constexpr const char* kNoCowReason =
    "its btrfs file system would not let it be written in place (no copy-on-write)";

// A file system as two sources name it: statfs()'s type number, which a 9p server can choose (it
// passes its host's on), and the type of its mount in the kernel's mount table, which no server
// chooses (mount_type_of()).
struct FileSystemType {
    std::uint32_t magic = 0;
    std::string name; // "ext4"
};

// The file system under an open descriptor, or the REASON it cannot be told; the tests give a
// stand-in that answers for the file system they want.
using FileSystemCall = Result<FileSystemType> (*)(int fd);

// fstatfs()'s type and mount_type_of() of `fd`.
Result<FileSystemType> file_system_of(int fd);

// Whether a file system of statfs's type `type` is on this computer's own disk, where every
// reader gets the same bytes: ext2, ext3, ext4, XFS, Btrfs, F2FS, ZFS, FAT, exFAT and ntfs3. No
// other is: not FUSE (sshfs, ntfs-3g), NFS, SMB, 9p, where a server could give Vermilion's reads
// one container and the loop device's another, nor tmpfs, overlay or anything else.
bool is_local_file_system(std::uint32_t type);

// The same by the type the mount table names: ext2, ext3, ext4, xfs, btrfs, f2fs, zfs, vfat,
// msdos, exfat and ntfs3. A file system is local only when both its statfs type and its mount's
// type are.
bool is_local_file_system_name(std::string_view name);

// Whether `free_bytes` holds `new_bytes` and 1% of `size` (the container's whole size) more.
bool disk_has_room(std::uint64_t free_bytes, std::uint64_t new_bytes, std::uint64_t size);

// Empty when the file system under `fd` is local by both its statfs type and its mount's type
// and, when `size` is not 0, can hold a file of `size` (FAT: under 4 GiB) and has room for
// `new_bytes` with 1% of `size` to spare (disk_has_room()); else the REASON: the system's,
// kNotLocalReason, kFatSizeReason or kNoRoomReason.
std::string file_system_fault(int fd, FileSystemCall file_system, std::uint64_t new_bytes,
                              std::uint64_t size);

// Makes the new, empty file `fd` no-copy-on-write when `file_system` says it lies on btrfs; the
// flag takes effect only before the first byte is written. Empty when done or not on btrfs, else
// the REASON: the system's, or kNoCowReason when the flag would not hold.
std::string write_in_place(int fd, FileSystemCall file_system);

} // namespace vermilion
