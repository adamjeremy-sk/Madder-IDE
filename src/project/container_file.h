// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The file of an encrypted project's container: made in a folder, never through a link, filled
// with random bytes, opened for use and grown, and only ever on this computer's own disk
// (project/container_file_system.h).

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/result.h"
#include "project/container_file_system.h"

namespace vermilion {

// Sizes are counted in units of this many bytes and shown as "GB".
inline constexpr std::uint64_t kContainerGigabyte = 1073741824;

// The smallest container made, its 16 MiB header included, and so the smallest file that opens.
// make(), open() and grow() take it as their `least` (the tests give a smaller one, as they give a
// cheap cost).
inline constexpr std::uint64_t kContainerLeastBytes = 268435456;

// The size suggested for a new container.
inline constexpr std::uint64_t kContainerSuggestedBytes = 5 * kContainerGigabyte;

// Every size is a whole number of these (the LUKS2 sector).
inline constexpr std::uint64_t kContainerBlockBytes = 4096;

// The random bytes written at a time, and the most written between two reports of progress.
inline constexpr std::uint64_t kContainerFillBytes = 1048576;
inline constexpr std::uint64_t kContainerReportBytes = 67108864;

// REASONs of "Could not make PATH: REASON" (or open, or grow); and those of the file system's
// (project/container_file_system.h).
inline constexpr const char* kContainerSizeReason =
    "the size is under 256 MB or not a whole number of 4096-byte blocks";
inline constexpr const char* kNotLargerReason = "it is already that size or larger";
inline constexpr const char* kContainerCancelledReason = "it was cancelled";
inline constexpr const char* kNotContainerNameReason = "that is not a container's file name";
inline constexpr const char* kNotPvpReason = "its name does not end in .madder";
inline constexpr const char* kNotPlainFileReason = "it is not an ordinary file";
inline constexpr const char* kOtherOwnerReason = "it belongs to another user";
inline constexpr const char* kNotThisFileReason = "another program moved its file meanwhile";

// How long a part file (container_part_name()) must have been left unwritten before a make in its
// folder removes it as what a stopped make left behind.
inline constexpr long kPartLeftoverSeconds = 3600;

// Told how far a fill has come, on the thread that fills: the bytes written so far and in all.
using ContainerProgress = std::function<void(std::uint64_t done, std::uint64_t total)>;

// Removes from the open folder `folder` what makes stopped by a crash or a power cut left there:
// entries named exactly as is_container_part_name() says, that are regular files, this user's own,
// and not written for kPartLeftoverSeconds (a make running meanwhile writes its file all along).
// Anything else is left as it is. ContainerFile::make() calls it first.
void remove_leftover_parts(int folder);

// A container file, open for reading and writing (close-on-exec), with its path where it really
// is and its size. The operations on an encrypted project use this one descriptor and never its
// path, so they act on the file that was checked. Not copyable; the descriptor is closed when the
// object goes. Every call waits for its work, so the IDE calls them from a worker thread.
class ContainerFile {
public:
    ContainerFile(ContainerFile&& other) noexcept;
    ContainerFile& operator=(ContainerFile&& other) noexcept;
    ~ContainerFile();

    ContainerFile(const ContainerFile&) = delete;
    ContainerFile& operator=(const ContainerFile&) = delete;

    // Makes the file `name` (container_file_name()) of `size` bytes in the folder `folder`, links
    // in `folder` followed, under its part name (container_part_name()) until give_name(). Refused
    // before anything is made, as "Could not make FOLDER/NAME: REASON": a name that is not
    // is_container_file_name (kNotContainerNameReason), a size under `least`, not a whole number
    // of kContainerBlockBytes or over 2^63 - 1 (kContainerSizeReason), a folder that cannot be
    // opened (the system's reason). Then remove_leftover_parts() of the folder. Refused still: a
    // folder whose `file_system` is not local by its statfs type and its mount's type
    // (kNotLocalReason), a size of 4 GiB or more on FAT (kFatSizeReason), and a disk without
    // disk_has_room (kNoRoomReason). The file is made with O_EXCL and O_NOFOLLOW, permissions
    // 0600: an empty answer when anything has the name or the part name already, a link included,
    // which is left as it was, so the caller can try again with another UUID. On btrfs it is then
    // made no-copy-on-write (FS_NOCOW_FL), or kNoCowReason. The file is then filled with random
    // bytes (getrandom()), a block of
    // kContainerFillBytes at a time; `cancel` (may be null) is looked at before every block, and
    // `progress` (may be empty) is told after every kContainerReportBytes and at the end. Then the
    // file and the folder are flushed to the disk. Cancel gives kContainerCancelledReason, a write
    // that fails the system's reason, getrandom() failing kNoRandomReason. Each time the file is
    // removed, if its name still leads to it.
    static Result<std::optional<ContainerFile>>
    make(const std::string& folder, const std::string& name, std::uint64_t size,
         const ContainerProgress& progress, const std::atomic<bool>* cancel,
         FileSystemCall file_system = file_system_of, std::uint64_t least = kContainerLeastBytes);

    // Opens the container file `path` for use, links above its name followed and a link at its
    // name refused. Refused as "Could not open PATH: REASON": a name that does not end in .madder
    // (kNotPvpReason; the place check knows containers by that ending), a file that cannot be
    // opened (kLinkReason for a link, else the system's reason), a `file_system` that is not
    // local (kNotLocalReason, as for make()), anything but an ordinary file
    // (kNotPlainFileReason), a file that is not this user's (getuid(); kOtherOwnerReason), and a
    // size Vermilion never makes: under `least` or not a whole number of
    // kContainerBlockBytes (luks_not_ours_reason).
    static Result<ContainerFile> open(const std::string& path,
                                      FileSystemCall file_system = file_system_of,
                                      std::uint64_t least = kContainerLeastBytes);

    // Grows the file from size() to `size`, filling the new bytes as make() does. Refused before
    // anything changes, as "Could not grow PATH: REASON": kContainerSizeReason as for make(), a
    // size not above size() (kNotLargerReason), kNotLocalReason, kFatSizeReason, and kNoRoomReason
    // for the new bytes. Cancel or a failed write cuts the file back to size(). Only the file
    // grows: the loop device and the file system inside learn the new size later, and only after
    // this returned.
    Status grow(std::uint64_t size, const ContainerProgress& progress,
                const std::atomic<bool>* cancel, FileSystemCall file_system = file_system_of,
                std::uint64_t least = kContainerLeastBytes);

    // Gives the file that make() made under the part name of `name` that name, in the same folder,
    // once its header has passed the check: renamed without replacing anything, and that name
    // then leads to this file. The path() is then the new one. Otherwise an error whose message
    // is the REASON of "Could not make PATH: REASON" (the system's, or kNotThisFileReason), and
    // the part file is left as it is.
    Status give_name(const std::string& name);

    int fd() const { return fd_; }
    // The folder the file was made or opened in, open (close-on-exec) for as long as the file is:
    // its header backup beside it is reached through this descriptor alone (header_backup.h).
    int folder() const { return folder_; }
    const std::string& path() const { return path_; }
    std::uint64_t size() const { return size_; }

private:
    ContainerFile(int fd, int folder, std::string path, std::uint64_t size);

    int fd_ = -1;     // -1 once moved from
    int folder_ = -1; // -1 once moved from
    std::string path_;
    std::uint64_t size_ = 0;
};

} // namespace vermilion
