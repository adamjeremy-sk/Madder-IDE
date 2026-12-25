// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A regular file opened for reading without waiting, and read no further than its size at the
// open, so that a FIFO, a device or a folder never hangs a reader.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/result.h"
#include "core/translate.h"

namespace vermilion {

// A regular file open for reading, and never anything else (LB-3: a FIFO, a link to a device or
// a folder, opened as a file, hung the editor). open() first looks at what the path names (stat)
// and refuses anything but a regular file before opening it, so the open routine of a device or
// a FIFO never runs (F8: a terminal's line raised, a tape rewound). It then opens the path
// without waiting (a FIFO with no writer would block an ordinary open), asks the open file what
// it is (fstat on the descriptor, so the answer is about the file actually opened, even when the
// path changes at the same moment), refuses anything but a regular file, and only then lets reads
// wait as usual. The size fstat gave is where reading ends: a file that grows while it is read is
// read only up to that size, so a read always ends. Main thread or worker thread; one object, one
// thread. Not copyable; the file is closed when the object goes.
class RegularFile {
public:
    RegularFile() = default;
    ~RegularFile();

    RegularFile(const RegularFile&) = delete;
    RegularFile& operator=(const RegularFile&) = delete;

    // Opens the file at `path` (a symbolic link is followed to its target). Call it once. Every
    // error reads "Could not read PATH: REASON", PATH as given: REASON is the system's reason
    // when the stat, the open or the fstat fails ("No such file or directory", "Permission
    // denied"), "Is a directory" for a folder, and kNotRegularReason for anything else that is not
    // a regular file (a FIFO, a device, a socket); a file already open is closed again then.
    Status open(const std::string& path);

    // The size fstat gave at the open: the most that read() returns in all. 0 before open().
    std::uint64_t size() const { return size_; }

    // The time the file was last modified, as the same fstat gave it: microseconds since the Unix
    // epoch (UTC), by file_time_us() (core/file_stamp.h), as every other look at a file's time.
    // 0 before open().
    std::int64_t mtime_us() const { return mtime_us_; }

    // Reads at most `capacity` bytes into `buffer`, never past size(): the number of bytes read,
    // or 0 at the end (the file ended, or size() bytes were read, or nothing is open). A read cut
    // short by a signal is tried again. An error reads "Could not read PATH: REASON".
    Result<std::size_t> read(char* buffer, std::size_t capacity);

    // Whether the open file has another time or size by now: somebody writes it while it is read,
    // and what was read may be half of the old and half of the new. True also when it cannot tell.
    bool changed_since_open() const;

    // REASON for a path that is neither a regular file nor a folder.
    static constexpr const char* kNotRegularReason = tr_later("Not a regular file");

private:
    int fd_ = -1;               // the open file, or -1
    std::string path_;          // as given to open(), for the messages
    std::uint64_t size_ = 0;    // fstat's size at the open
    std::int64_t mtime_us_ = 0; // fstat's modified time at the open, in microseconds
    std::uint64_t done_ = 0;    // bytes read so far
};

} // namespace vermilion
