// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The name map parsed line by line, read from its file, checked against the program and searched.

#include "project/name_map.h"

#include <glib.h>

#include <algorithm>
#include <utility>

#include "core/regular_file.h"
#include "project/elf_build_id.h"

namespace madder {

namespace {

// The value of 1 to 16 lower-case hex digits, the whole of `text`.
std::optional<std::uint64_t> hex_number(std::string_view text) {
    if (text.empty() || text.size() > 16) {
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

bool valid_build_id(std::string_view id) {
    return id.size() >= 2 && id.size() <= 128 && id.size() % 2 == 0 &&
           std::all_of(id.begin(), id.end(),
                       [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= kNameMapMaxName &&
           g_utf8_validate(name.data(), static_cast<gssize>(name.size()), nullptr) &&
           std::none_of(name.begin(), name.end(), [](char c) {
               const auto byte = static_cast<unsigned char>(c);
               return byte < 0x20 || byte == 0x7f;
           });
}

// The function on `line`, which must start at or after `end_before`; none when it is malformed.
std::optional<NamedFunction> parse_function(std::string_view line, std::uint64_t end_before) {
    const std::size_t first = line.find(' ');
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t second = line.find(' ', first + 1);
    if (second == std::string_view::npos) {
        return std::nullopt;
    }
    const auto start = hex_number(line.substr(0, first));
    const auto size = hex_number(line.substr(first + 1, second - first - 1));
    const std::string_view name = line.substr(second + 1);
    if (!start || !size || *size == 0 || *start < end_before || *size > UINT64_MAX - *start ||
        !valid_name(name)) {
        return std::nullopt;
    }
    return NamedFunction{*start, *size, std::string(name)};
}

Result<NameMap> refused_line(std::size_t number) {
    return Result<NameMap>::err(
        Error{"line " + std::to_string(number) + " is not in the name map's form"});
}

Result<NameMap> unusable(const std::string& path, const std::string& reason) {
    return Result<NameMap>::err(Error{"Could not use the name map " + path + ": " + reason});
}

// The same for an error of RegularFile, whose "Could not read PATH: " is replaced.
Result<NameMap> unreadable(const std::string& path, const Error& error) {
    const std::string read = "Could not read " + path + ": ";
    const std::string& text = error.message;
    return unusable(path, text.rfind(read, 0) == 0 ? text.substr(read.size()) : text);
}

} // namespace

std::optional<FunctionAt> NameMap::lookup(std::uint64_t offset) const {
    const auto after = std::upper_bound(
        functions_.begin(), functions_.end(), offset,
        [](std::uint64_t value, const NamedFunction& function) { return value < function.start; });
    if (after == functions_.begin()) {
        return std::nullopt;
    }
    const NamedFunction& function = *(after - 1);
    if (offset - function.start >= function.size) {
        return std::nullopt;
    }
    return FunctionAt{function.name, offset - function.start};
}

Result<NameMap> parse_name_map(std::string_view text) {
    NameMap map;
    std::uint64_t end_before = 0;
    std::size_t number = 0;
    while (!text.empty()) {
        ++number;
        const std::size_t newline = text.find('\n');
        const std::string_view line = text.substr(0, newline);
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
        if (number == 1) {
            if (line.substr(0, kNameMapHeader.size()) != kNameMapHeader ||
                !valid_build_id(line.substr(kNameMapHeader.size()))) {
                return refused_line(1);
            }
            map.build_id_ = std::string(line.substr(kNameMapHeader.size()));
            continue;
        }
        std::optional<NamedFunction> function = parse_function(line, end_before);
        if (!function) {
            return refused_line(number);
        }
        end_before = function->start + function->size;
        map.functions_.push_back(std::move(*function));
    }
    if (map.build_id_.empty()) {
        return refused_line(1);
    }
    return Result<NameMap>::ok(std::move(map));
}

Result<NameMap> read_name_map(const std::string& map_path, int program_fd) {
    vermilion::RegularFile file;
    if (Status opened = file.open(map_path); !opened) {
        return unreadable(map_path, opened.error());
    }
    if (file.size() > kNameMapMaxBytes) {
        return unusable(map_path, "it is larger than 32 MiB");
    }
    std::string text(file.size(), '\0');
    std::size_t done = 0;
    while (done < text.size()) {
        Result<std::size_t> got = file.read(text.data() + done, text.size() - done);
        if (!got) {
            return unreadable(map_path, got.error());
        }
        if (got.value() == 0) {
            break;
        }
        done += got.value();
    }
    text.resize(done);
    Result<NameMap> map = parse_name_map(text);
    if (!map) {
        return unusable(map_path, map.error().message);
    }
    Result<std::string> program_id = elf_build_id(program_fd);
    if (!program_id) {
        return unusable(map_path,
                        "the program's build ID could not be read: " + program_id.error().message);
    }
    if (program_id.value() != map.value().build_id()) {
        return unusable(map_path, "it was made for another build of the program");
    }
    return map;
}

} // namespace madder
