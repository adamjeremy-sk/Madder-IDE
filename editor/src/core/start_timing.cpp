// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads when this process started and how long ago that was, for the start-up lines.

#include "core/start_timing.h"

#include <glib.h>
#include <time.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace vermilion {
namespace {

// The number of a word: the digits 0 to 9 alone, in 64 bits. Nothing when it is empty, holds a
// character outside 0 to 9, or does not fit in 64 bits.
std::optional<std::uint64_t> number_of(std::string_view word) {
    if (word.empty()) {
        return std::nullopt;
    }
    const std::uint64_t max = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t value = 0;
    for (const char c : word) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (value > (max - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    return value;
}

// The start of this process in clock ticks after boot, from /proc/self/stat.
std::optional<std::uint64_t> self_start_ticks() {
    gchar* contents = nullptr;
    gsize length = 0;
    if (!g_file_get_contents("/proc/self/stat", &contents, &length, nullptr)) {
        return std::nullopt;
    }
    std::unique_ptr<gchar, decltype(&g_free)> text(contents, &g_free);
    return parse_start_ticks(std::string_view(text.get(), length));
}

} // namespace

std::optional<std::uint64_t> parse_start_ticks(std::string_view stat) {
    const std::size_t close = stat.rfind(')');
    if (close == std::string_view::npos) {
        return std::nullopt;
    }
    std::size_t field = 3; // the first word after the last ')'
    std::size_t i = close + 1;
    while (i < stat.size()) {
        while (i < stat.size() && (stat[i] == ' ' || stat[i] == '\n')) {
            ++i;
        }
        if (i >= stat.size()) {
            break;
        }
        std::size_t start = i;
        while (i < stat.size() && stat[i] != ' ' && stat[i] != '\n') {
            ++i;
        }
        if (field == 22) {
            return number_of(stat.substr(start, i - start));
        }
        ++field;
    }
    return std::nullopt;
}

std::optional<std::int64_t> ms_since_start(std::uint64_t ticks, long ticks_per_second,
                                           std::int64_t now_us) {
    if (ticks_per_second < 1 || ticks_per_second > 1000000L || now_us < 0) {
        return std::nullopt;
    }
    const std::uint64_t tps = static_cast<std::uint64_t>(ticks_per_second);
    const std::uint64_t now = static_cast<std::uint64_t>(now_us);
    const std::uint64_t seconds = ticks / tps;
    if (seconds > now / 1000000) {
        return std::nullopt;
    }
    const std::uint64_t start_us = seconds * 1000000 + (ticks % tps) * 1000000 / tps;
    if (start_us > now) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>((now - start_us) / 1000);
}

std::optional<std::int64_t> process_age_ms() {
    static const std::optional<std::uint64_t> start = self_start_ticks();
    if (!start.has_value()) {
        return std::nullopt;
    }
    struct timespec now;
    if (clock_gettime(CLOCK_BOOTTIME, &now) != 0) {
        return std::nullopt;
    }
    const std::int64_t now_us = static_cast<std::int64_t>(now.tv_sec) * 1000000 +
                                static_cast<std::int64_t>(now.tv_nsec) / 1000;
    return ms_since_start(*start, sysconf(_SC_CLK_TCK), now_us);
}

std::string start_line(std::string_view what, std::optional<std::int64_t> age_ms) {
    std::string line = "Start: ";
    line.append(what);
    if (age_ms.has_value()) {
        line.append(" at ");
        line.append(std::to_string(*age_ms));
        line.append(" ms");
    } else {
        line.append(" at an unknown time");
    }
    return line;
}

bool warmups_off(const char* value) {
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}

} // namespace vermilion
