// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One file read from an open folder without following a link, so nothing can be swapped in between
// a look at its name and the reading of it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace vermilion {

// What read_folder_file() found at a name.
enum class FolderRead {
    Read,    // the file's bytes
    Missing, // nothing has that name
    Refused, // something is there that is not read, or the read failed
};

struct FolderBytes {
    FolderRead state = FolderRead::Missing;
    std::string bytes; // with Read
    // With Read: the modified time, microseconds since the Unix epoch. A time no clock gives, which
    // an archive can hold, is moved to the nearest one that fits.
    std::int64_t mtime_us = 0;
    std::string message; // with Refused: "Could not read PATH: REASON"
};

// REASON for a link where a real file or folder must be.
inline constexpr const char* kLinkReason = "link not allowed";

// Reads the whole regular file `name` of the folder open as `folder`; `path` is its path, for the
// message. The name is looked at first and again once it is open (O_NOFOLLOW). Refused, without
// reading any of it: a link (kLinkReason), a folder ("Is a directory"), anything else that is not
// a regular file (RegularFile::kNotRegularReason), and a file larger than `max_bytes`
// (xml_too_large_reason). A file that grows while it is read is read up to the size it had, and one
// that shrinks gives what is left. Blocks on the disk alone: a FIFO or a device is never opened.
FolderBytes read_folder_file(int folder, const std::string& name, const std::string& path,
                             std::size_t max_bytes);

} // namespace vermilion
