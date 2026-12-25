// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes the lines of a file's open: its check, its read, its language and its first frame.

#include "core/open_timing.h"

namespace vermilion {

std::int64_t whole_ms(std::int64_t us) {
    if (us < 0) {
        return 0;
    }
    return us / 1000;
}

std::string checked_line(std::string_view name, std::int64_t check_us) {
    std::string line = "Open: ";
    line += name;
    line += " checked in " + std::to_string(whole_ms(check_us)) + " ms";
    return line;
}

std::string opened_line(std::string_view name, std::string_view language, const LoadTimes& times,
                        std::int64_t shown_us) {
    std::int64_t shown_ms = 0;
    if (times.started_us >= 0 && shown_us >= times.started_us) {
        shown_ms = whole_ms(shown_us - times.started_us);
    }
    std::string line = "Open: ";
    line += name;
    line += " (";
    line += language;
    line += ") read in " + std::to_string(whole_ms(times.read_us)) + " ms, language in " +
            std::to_string(whole_ms(times.language_us)) + " ms, shown at " +
            std::to_string(shown_ms) + " ms";
    return line;
}

} // namespace vermilion
