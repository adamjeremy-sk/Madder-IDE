// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container's header area read and written whole, and its backup in a hidden file beside the
// container: read only when it is exactly what Vermilion writes, written only through a part file
// renamed over it.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/result.h"
#include "project/luks_header.h"

namespace vermilion {

// The header area: both header copies and the key slots' area, everything before the data, which
// the header check pins at 16 MiB. A change of the keys rewrites only bytes in it; a grow none.
inline constexpr std::uint64_t kHeaderAreaBytes = kLuksDataOffset;

// The REASON, with the system's after ": ", when a make cannot write the backup.
inline constexpr const char* kBackupNotWrittenReason =
    "the copy of its header kept beside it could not be written";

// The backup of the container file `container_name`: ".NAME.header", hidden; and the name it has
// while it is written: ".NAME.header.part". Neither is a container's name or its part name.
std::string header_backup_name(std::string_view container_name);
std::string header_backup_part_name(std::string_view container_name);

// The first kHeaderAreaBytes of the open file `fd`, read with pread() alone. The error's message
// is the system's reason, or "the file is too short".
Result<std::string> read_header_area(int fd);

// Told how many bytes of the area a write has put in so far; true stops it there, as a crash
// would, with nothing synced (the tests' cut points; empty in Vermilion).
using AreaCut = std::function<bool(std::uint64_t written)>;

// The REASON of a write or a change stopped at a test's cut point.
inline constexpr const char* kStoppedAtCutReason = "it was stopped at a test's cut point";

// Writes `area` (kHeaderAreaBytes) at the start of the open file `fd`: one pwrite() loop from
// offset 0, a MiB at a time (`cut`, if given, is told after each), then fdatasync(), then the area
// read back, which must be `area` (else kHeaderChangedReason). Errors carry the system's reason.
Status write_header_area(int fd, std::string_view area, const AreaCut& cut = {});

// The backup of the container `container_name` in the open folder `folder`, read whole; nothing
// when there is none that Vermilion would have written: only a regular file of exactly
// kHeaderAreaBytes, mode 0600, owned by `owner` (the real user) is read. A link is never followed
// and a FIFO or a device never opened; the name is looked at before the open and again once open.
// A read that fails is no backup either.
std::optional<std::string> read_header_backup(int folder, std::string_view container_name,
                                              uid_t owner);

// A backup while it is written: its part file, which cryptsetup may change through fd() before
// commit() puts it in the backup's place. The folder descriptor is the caller's (the container
// file's folder(), which outlives this). Not copyable; the part file is removed when the object
// goes, unless it was committed or left.
class HeaderBackupPart {
public:
    HeaderBackupPart(HeaderBackupPart&& other) noexcept;
    HeaderBackupPart& operator=(HeaderBackupPart&&) = delete;
    HeaderBackupPart(const HeaderBackupPart&) = delete;
    HeaderBackupPart& operator=(const HeaderBackupPart&) = delete;
    ~HeaderBackupPart();

    // Makes the part file of the container `container_name` in the open folder `folder`, holding
    // `area` (kHeaderAreaBytes, else "the header area is cut short"): whatever has the part name
    // is removed first (only a crash leaves one: one Vermilion at a time has the container), then
    // the file is made with O_CREAT | O_EXCL | O_NOFOLLOW, mode 0600 whatever the umask, and
    // `area` written. Errors carry the system's reason, and nothing is left behind.
    static Result<HeaderBackupPart> make(int folder, std::string_view container_name,
                                         std::string_view area);

    int fd() const { return fd_; } // read-write, close-on-exec

    // The part file synced, renamed over the backup, then the folder synced. An error with the
    // system's reason when the sync or the rename fails, and the part file is removed; the backup
    // is then as it was.
    Status commit();

    // Leaves the part file where it is, as a crash would (the tests' cut points).
    void leave() { name_.clear(); }

private:
    HeaderBackupPart(int folder, std::string container_name, int fd);

    int folder_ = -1;
    std::string container_name_;
    std::string name_; // the part name; empty once committed or left
    int fd_ = -1;      // -1 once moved from
};

// Writes `area` as the backup of the container `container_name` in the open folder `folder`:
// HeaderBackupPart::make(), then commit(). Errors as theirs.
Status write_header_backup(int folder, std::string_view container_name, std::string_view area);

} // namespace vermilion
