// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The checks an encrypted project's container passes while it is opened: no other program with its
// file open, its header and the start of its data the same as when they were checked, and its file
// system mounted exactly where and how Vermilion expects.

#pragma once

#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "project/luks_header.h"

namespace vermilion {

// Where an ext4 file system's superblock lies in the file when the data area is not encrypted.
inline constexpr std::uint64_t kSuperblockOffset = kLuksDataOffset + 1024;
inline constexpr std::size_t kSuperblockBytes = 1024;

// REASONs of "Could not open PATH: REASON".
inline constexpr const char* kOtherProgramReason =
    "another program has its file open; close that program, then try again";
inline constexpr const char* kNoLeaseReason =
    "the system gives Vermilion no lease on its file, so Vermilion cannot tell whether another "
    "program opens it";
inline constexpr const char* kOthersMayWriteReason =
    "other users may write to its file, and its permissions could not be made yours alone";
inline constexpr const char* kHeaderChangedReason = "its header changed while it was being opened";
inline constexpr const char* kPlainDataReason = "its data is not encrypted";
inline constexpr const char* kNotExt4Reason = "it does not hold an ext4 file system";
inline constexpr const char* kMountReason =
    "it was not mounted as Vermilion asks: read-write, from its own drive, without set-user-ID "
    "programs or device files";

// Whether `superblock` (the kSuperblockBytes at kSuperblockOffset) reads as an ext4 superblock the
// kernel would mount: the magic 0xEF53 at 56, a block size of at most 64 KiB (the log at 24 at most
// 6), revision 0 or 1 (at 76), and neither the inodes (at 40) nor the blocks (at 32) per group 0.
// All little-endian. Encrypted data reads so about once in 10^14 openings; a plain ext4 always.
bool looks_like_plain_ext4(std::string_view superblock);

// A write lease on the container's own descriptor, held while it is opened, so that no other
// program can open its file meanwhile without Vermilion seeing it (pass 3's R2). The kernel grants
// it only while no other open file of it exists anywhere, for reading or writing, and breaks it as
// soon as one is opened or truncated; that program's open waits until the lease is released. A
// read lease cannot serve: the kernel refuses one while the container's own descriptor, which
// udisks needs read-write, is open. Breaking a lease sends no signal: none is sent to this
// process, whose default for SIGIO would end it. The lease is what stops a second writer that
// puts the bytes back before the open reads them again (check_unchanged() cannot see that one).
// Not copyable; released when the object goes.
class FileLease {
public:
    FileLease(FileLease&& other) noexcept;
    FileLease& operator=(FileLease&&) = delete;
    FileLease(const FileLease&) = delete;
    FileLease& operator=(const FileLease&) = delete;
    ~FileLease();

    // Takes the lease on `fd`, open read-write, once the file is its owner's alone: its access ACL
    // removed, its mode 0600 (on FAT and exFAT, whose mount sets every file's mode, at least no
    // write for others), else kOthersMayWriteReason. An error with kOtherProgramReason while
    // another open file of it exists, and kNoLeaseReason for any other refusal (leases turned off
    // by fs.leases-enable, or a file system without them): nothing goes on without the lease.
    // ext2/3/4, XFS, Btrfs, F2FS, FAT, exFAT, ntfs3 and ZFS all give leases (the kernel's
    // generic_setlease(), opt-in from Linux 7.0 and set by each of them).
    static Result<FileLease> take(int fd);

    bool held() const { return fd_ >= 0; } // false only once moved from
    // Whether another program has opened or truncated the file since the lease was taken.
    bool broken() const;

private:
    explicit FileLease(int fd) : fd_(fd) {}
    int fd_ = -1;
};

// The first kLuksHeaderBytes of the open file `fd`, read with pread() alone. The error's message
// is the system's reason, or "the file is too short".
Result<std::string> read_header_bytes(int fd);

// Reads the header and the superblock's place again through `fd`: the header must be the bytes
// `header` checked earlier (else kHeaderChangedReason) and the superblock's place must not
// looks_like_plain_ext4 (else kPlainDataReason). Errors as read_header_bytes() when it cannot read.
// It sees only what is there when it reads: bytes changed and put back before then go unseen,
// though the kernel may have used them meanwhile (the lease, not this, stops that writer).
Status check_unchanged(int fd, std::string_view header);

// Where udisks mounts a container with the digits D: BASE/USER/D, for one of `bases` (/media on
// 24.04, /run/media from 26.04 on).
struct MountPlaces {
    std::vector<std::string> bases = {"/media", "/run/media"};
    std::string user; // the account's name; empty: this account's (getuid())
};

// The command that removes the folder `folder`, left empty in a container's place by a power cut,
// as the person types it: "sudo rmdir FOLDER", the folder in single quotes when it holds anything
// but letters, digits and "/._-".
std::string leftover_folder_command(const std::string& folder);

// Checks that udisks mounted the cleartext device `device` of the container with `digits` at
// exactly `mount_point` = BASE/USER/DIGITS (`places`), and that the mount on top there in `table`
// (the text of a mount table, parse_mount_table()) is that device's, from its root folder, ext4,
// read-write by the mount and by the file system, with nosuid and nodev. The error's message is a
// REASON: the leftover folder's (with its command), the place's, kMountTableReason, kNotExt4Reason
// or kMountReason.
Status check_mount(const std::string& mount_point, const std::string& digits, dev_t device,
                   const MountPlaces& places, std::string_view table);

// The text of /proc/self/mountinfo; an error with kMountTableReason when it cannot be read.
Result<std::string> read_mount_table();

} // namespace vermilion
