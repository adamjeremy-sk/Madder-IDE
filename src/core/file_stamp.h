// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A document's record of its file (the baseline) and what a look at the file on disk returns.

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace vermilion {

// A file's modified time in microseconds since the Unix epoch (UTC), from the seconds and the
// microseconds the system gives. The seconds are first held between -9,000,000,000,000 and
// 9,000,000,000,000 (about 285,000 years either way): an archive can give a file a time so far off
// that its microseconds do not fit in 64 bits (LB-30). Every look at a file's time goes through
// here, so that two looks at the same file agree.
constexpr std::int64_t file_time_us(std::int64_t seconds, std::int64_t microseconds) {
    constexpr std::int64_t kLimit = 9000000000000;
    return std::clamp(seconds, -kLimit, kLimit) * 1000000 + microseconds;
}

// What a document remembers about its file after every load, reload and own save. The time is in
// microseconds since the Unix epoch (UTC), as everywhere else in the program.
struct FileStamp {
    std::int64_t mtime_us = 0;
    std::uint64_t size = 0;
    std::optional<std::uint64_t> hash; // the hash of the file's bytes; empty until it is known

    // A document restored by crash recovery knows only its file's time (the time stored with the
    // copy). Its size and hash are not known, so `size` and `hash` mean nothing while this is true.
    bool time_only = false;
};

// What looking at the file on disk returns: no content, only its state.
struct DiskState {
    bool exists = false;
    std::int64_t mtime_us = 0;
    std::uint64_t size = 0;
};

} // namespace vermilion
