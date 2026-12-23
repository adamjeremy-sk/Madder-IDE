// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lines of /proc/PID/maps read strictly, and an address placed in the file mapped there.

#include "project/process_maps.h"

#include <utility>

namespace vermilion {

namespace {

constexpr std::string_view kDeleted = " (deleted)";

// The value of 1 to `max_digits` lower-case hex digits, the whole of `text`.
std::optional<std::uint64_t> hex_number(std::string_view text, std::size_t max_digits) {
    if (text.empty() || text.size() > max_digits) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : text) {
        int digit = 0;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else {
            return std::nullopt;
        }
        value = value * 16 + static_cast<std::uint64_t>(digit);
    }
    return value;
}

// The value of 1 to 19 decimal digits (always within 64 bits), the whole of `text`.
std::optional<std::uint64_t> decimal_number(std::string_view text) {
    if (text.empty() || text.size() > 19) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return value;
}

// The text of `rest` before the first `separator`, both taken off `rest`; none without one.
std::optional<std::string_view> take_until(std::string_view& rest, char separator) {
    const std::size_t at = rest.find(separator);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view field = rest.substr(0, at);
    rest.remove_prefix(at + 1);
    return field;
}

bool valid_perms(std::string_view p) {
    return p.size() == 4 && (p[0] == 'r' || p[0] == '-') && (p[1] == 'w' || p[1] == '-') &&
           (p[2] == 'x' || p[2] == '-') && (p[3] == 'p' || p[3] == 's');
}

std::optional<MapsEntry> parse_line(std::string_view line) {
    const auto start = take_until(line, '-');
    const auto end = take_until(line, ' ');
    const auto perms = take_until(line, ' ');
    const auto offset = take_until(line, ' ');
    const auto major = take_until(line, ':');
    const auto minor = take_until(line, ' ');
    if (!start || !end || !perms || !offset || !major || !minor) {
        return std::nullopt;
    }
    // The inode ends the line or is followed by spaces and the path.
    const std::size_t space = line.find(' ');
    const std::string_view inode = line.substr(0, space);
    std::string_view path = space == std::string_view::npos ? "" : line.substr(space + 1);
    while (!path.empty() && path.front() == ' ') {
        path.remove_prefix(1);
    }

    MapsEntry entry;
    const auto start_value = hex_number(*start, 16);
    const auto end_value = hex_number(*end, 16);
    const auto offset_value = hex_number(*offset, 16);
    const auto major_value = hex_number(*major, 8);
    const auto minor_value = hex_number(*minor, 8);
    const auto inode_value = decimal_number(inode);
    if (!start_value || !end_value || *start_value >= *end_value || !valid_perms(*perms) ||
        !offset_value || !major_value || !minor_value || !inode_value) {
        return std::nullopt;
    }
    entry.start = *start_value;
    entry.end = *end_value;
    entry.perms = std::string(*perms);
    entry.offset = *offset_value;
    entry.dev_major = static_cast<std::uint32_t>(*major_value);
    entry.dev_minor = static_cast<std::uint32_t>(*minor_value);
    entry.inode = *inode_value;
    if (path.size() > kDeleted.size() && path.substr(path.size() - kDeleted.size()) == kDeleted) {
        path.remove_suffix(kDeleted.size());
        entry.deleted = true;
    }
    entry.path = std::string(path);
    return entry;
}

bool same_file(const MapsEntry& a, const MapsEntry& b) {
    return a.inode == b.inode && a.dev_major == b.dev_major && a.dev_minor == b.dev_minor &&
           a.path == b.path;
}

} // namespace

Result<std::vector<MapsEntry>> parse_process_maps(std::string_view text) {
    std::vector<MapsEntry> entries;
    std::size_t number = 0;
    while (!text.empty()) {
        ++number;
        const std::size_t newline = text.find('\n');
        const std::string_view line = text.substr(0, newline);
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
        std::optional<MapsEntry> entry = parse_line(line);
        if (!entry) {
            return Result<std::vector<MapsEntry>>::err(
                Error{"Could not read the memory maps: line " + std::to_string(number) +
                      " is not in the kernel's form"});
        }
        entries.push_back(std::move(*entry));
    }
    return Result<std::vector<MapsEntry>>::ok(std::move(entries));
}

std::optional<MapsLocation> locate(const std::vector<MapsEntry>& maps, std::uint64_t address) {
    const MapsEntry* holder = nullptr;
    for (const MapsEntry& entry : maps) {
        if (entry.start <= address && address < entry.end) {
            holder = &entry;
            break;
        }
    }
    if (holder == nullptr || holder->inode == 0 || holder->path.empty() ||
        holder->path.front() != '/') {
        return std::nullopt;
    }
    const MapsEntry* base = nullptr;
    for (const MapsEntry& entry : maps) {
        if (entry.offset == 0 && entry.start <= address && same_file(entry, *holder) &&
            (base == nullptr || entry.start > base->start)) {
            base = &entry;
        }
    }
    if (base == nullptr) {
        return std::nullopt;
    }
    return MapsLocation{holder->path, holder->deleted, address - base->start};
}

} // namespace vermilion
