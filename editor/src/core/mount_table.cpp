// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The mount table as /proc/self/mountinfo gives it: for each mount its device, its folder, its type
// and its options, so that an opened container is known to be mounted where and how Vermilion
// expects, and a name below an open container's mount point is known to lie inside it.

#include "core/mount_table.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <utility>

namespace vermilion {

namespace {

// The parts of `text` between each `mark`, empty parts kept.
std::vector<std::string_view> split(std::string_view text, char mark) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (std::size_t end = text.find(mark); end != std::string_view::npos;
         end = text.find(mark, start)) {
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    parts.push_back(text.substr(start));
    return parts;
}

// Puts `field` into `text` with each backslash and three octal digits read as the byte they stand
// for; false when a backslash stands otherwise.
bool unescape(std::string_view field, std::string& text) {
    auto octal = [](char c) { return c >= '0' && c <= '7'; };
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (field[i] != '\\') {
            text.push_back(field[i]);
            continue;
        }
        if (field.size() - i < 4 || field[i + 1] > '3' || !octal(field[i + 1]) ||
            !octal(field[i + 2]) || !octal(field[i + 3])) {
            return false;
        }
        text.push_back(
            char((field[i + 1] - '0') * 64 + (field[i + 2] - '0') * 8 + (field[i + 3] - '0')));
        i += 3;
    }
    return true;
}

// Puts the comma-separated options of `field` into `options`, each read back as unescape() does.
bool unescape_options(std::string_view field, std::vector<std::string>& options) {
    for (std::string_view part : split(field, ',')) {
        if (!unescape(part, options.emplace_back())) {
            return false;
        }
    }
    return true;
}

// Puts the device "MAJ:MIN", two decimal numbers, into `entry`.
bool parse_device(std::string_view field, MountEntry& entry) {
    const std::vector<std::string_view> parts = split(field, ':');
    guint64 dev_major = 0;
    guint64 dev_minor = 0;
    if (parts.size() != 2 ||
        !g_ascii_string_to_unsigned(std::string(parts[0]).c_str(), 10, 0, G_MAXUINT, &dev_major,
                                    nullptr) ||
        !g_ascii_string_to_unsigned(std::string(parts[1]).c_str(), 10, 0, G_MAXUINT, &dev_minor,
                                    nullptr)) {
        return false;
    }
    entry.dev_major = static_cast<unsigned int>(dev_major);
    entry.dev_minor = static_cast<unsigned int>(dev_minor);
    return true;
}

// One line of the table, or nothing when it is not in the kernel's form.
std::optional<MountEntry> parse_line(std::string_view line) {
    const std::vector<std::string_view> fields = split(line, ' ');
    const auto dash = std::find(fields.begin() + std::min<std::size_t>(fields.size(), 6),
                                fields.end(), std::string_view("-"));
    if (dash == fields.end() || fields.end() - dash != 4) {
        return std::nullopt;
    }
    MountEntry entry;
    guint64 mount_id = 0;
    if (!g_ascii_string_to_unsigned(std::string(fields[0]).c_str(), 10, 0, G_MAXUINT, &mount_id,
                                    nullptr)) {
        return std::nullopt;
    }
    entry.mount_id = static_cast<unsigned int>(mount_id);
    if (!parse_device(fields[2], entry) || !unescape(fields[3], entry.root) ||
        !unescape(fields[4], entry.mount_point) || !unescape_options(fields[5], entry.options) ||
        !unescape(dash[1], entry.fstype) || !unescape_options(dash[3], entry.super_options)) {
        return std::nullopt;
    }
    return entry;
}

} // namespace

Result<std::vector<MountEntry>> parse_mount_table(std::string_view text) {
    std::vector<MountEntry> table;
    for (std::string_view line : split(text, '\n')) {
        if (line.empty()) {
            continue;
        }
        std::optional<MountEntry> entry = parse_line(line);
        if (!entry) {
            return Result<std::vector<MountEntry>>::err(Error{kMountTableReason});
        }
        table.push_back(std::move(*entry));
    }
    return Result<std::vector<MountEntry>>::ok(std::move(table));
}

std::optional<MountEntry> mount_with_id(const std::vector<MountEntry>& table,
                                        unsigned int mount_id) {
    for (const MountEntry& entry : table) {
        if (entry.mount_id == mount_id) {
            return entry;
        }
    }
    return std::nullopt;
}

Result<std::string> mount_type_of(int fd) {
    struct statx info {};
    if (::statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &info) != 0) {
        return Result<std::string>::err({g_strerror(errno)});
    }
    g_autofree char* text = nullptr;
    gsize length = 0;
    if ((info.stx_mask & STATX_MNT_ID) == 0 ||
        !g_file_get_contents("/proc/self/mountinfo", &text, &length, nullptr)) {
        return Result<std::string>::err({kMountTableReason});
    }
    const Result<std::vector<MountEntry>> table = parse_mount_table({text, length});
    const std::optional<MountEntry> entry =
        table ? mount_with_id(table.value(), static_cast<unsigned int>(info.stx_mnt_id))
              : std::nullopt;
    if (!entry) {
        return Result<std::string>::err({kMountTableReason});
    }
    return Result<std::string>::ok(entry->fstype);
}

std::optional<MountEntry> mount_at(const std::vector<MountEntry>& table,
                                   std::string_view mount_point) {
    for (auto it = table.rbegin(); it != table.rend(); ++it) {
        if (it->mount_point == mount_point) {
            return *it;
        }
    }
    return std::nullopt;
}

bool has_mount_options(const MountEntry& entry, const std::vector<std::string>& wanted) {
    return std::all_of(wanted.begin(), wanted.end(), [&](const std::string& option) {
        return std::find(entry.options.begin(), entry.options.end(), option) != entry.options.end();
    });
}

} // namespace vermilion
