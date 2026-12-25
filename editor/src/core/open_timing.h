// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lines of a file's open: how long its check, its read and its language
// took, and when its tab was shown.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace vermilion {

// The times of one load of a file into its tab, in microseconds of the monotonic clock
// (g_get_monotonic_time): when the load began, and how long the read and the language took.
struct LoadTimes {
    // The moment the load began; 0 before the first load.
    std::int64_t started_us = 0;
    // From the start of the load to its end, when the file's text is in the buffer; 0 while the
    // load runs.
    std::int64_t read_us = 0;
    // Choosing the language from the file's name and setting it (GtkSourceView reads a language's
    // definition the first time it is used); 0 until the language is set.
    std::int64_t language_us = 0;
};

// The whole milliseconds of `us` microseconds, rounded down; 0 for a negative `us`.
std::int64_t whole_ms(std::int64_t us);

// The line for a file's check before it loads (its encoding, line endings and hash), for
// example "Open: main.cpp checked in 3 ms": "Open: " `name` " checked in " whole_ms(check_us)
// " ms".
std::string checked_line(std::string_view name, std::int64_t check_us);

// The line for a file's load, for example
// "Open: main.cpp (C++) read in 12 ms, language in 31 ms, shown at 52 ms": "Open: " `name` " ("
// `language` ") read in " whole_ms(times.read_us) " ms, language in " whole_ms(times.language_us)
// " ms, shown at " the milliseconds " ms". The milliseconds are those from times.started_us to
// `shown_us`, the moment the window painted its next frame after the language was set, rounded
// down; 0 when started_us is negative or shown_us comes before it.
std::string opened_line(std::string_view name, std::string_view language, const LoadTimes& times,
                        std::int64_t shown_us);

} // namespace vermilion
