// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A program's name map (tools/name_map.sh), read strictly and checked against the program's build
// ID, which names the function at an offset from the program's load base.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace vermilion {

// The largest name map read (the IDE's is about 8 MiB in a build without optimisation).
inline constexpr std::uint64_t kNameMapMaxBytes = 32 * 1024 * 1024;
// The map's first line before the build ID.
inline constexpr std::string_view kNameMapHeader = "vermilion-names 1 ";
// The longest name a map may hold, in bytes (the script shortens longer ones), so that a crash
// note naming 64 frames stays small whatever map it was given.
inline constexpr std::size_t kNameMapMaxName = 4096;

// One function of a map: its range of offsets from the load base, and its name as nm demangled it.
struct NamedFunction {
    std::uint64_t start = 0;
    std::uint64_t size = 0;
    std::string name;
};

// What lookup() found.
struct FunctionAt {
    std::string name;         // a copy of at most kNameMapMaxName bytes
    std::uint64_t offset = 0; // from the function's start
};

// The functions of one build of a program, sorted by their start, none overlapping another.
class NameMap {
public:
    // The build ID of the program the map was made from, in lower-case hex.
    const std::string& build_id() const { return build_id_; }
    // How many functions it names.
    std::size_t size() const { return functions_.size(); }

    // The function whose range holds `offset`, an offset from the program's load base (what
    // locate() in process_maps.h gives), and how far into it; none between or outside functions.
    // A return address points after its call, which may be the next function's first byte when
    // the call ends its function: the caller passes a return address less 1.
    std::optional<FunctionAt> lookup(std::uint64_t offset) const;

private:
    friend Result<NameMap> parse_name_map(std::string_view text);
    std::string build_id_;
    std::vector<NamedFunction> functions_;
};

// The map in `text`: the line "vermilion-names 1 BUILD-ID" (2 to 128 lower-case hex digits, an
// even number), then one line per function, "START SIZE NAME", START and SIZE of 1 to 16
// lower-case hex digits, SIZE above 0, NAME not empty, at most kNameMapMaxName bytes, valid UTF-8
// (the IDE shows it) and with no control character; each line
// ends with a newline, the last one optionally; the functions sorted by START, each starting at
// or after the end of the one before. Any other text is refused; an error is the REASON alone,
// "line N is not in the name map's form", which quotes nothing of the line.
Result<NameMap> parse_name_map(std::string_view text);

// The name map at `map_path` (a regular file of at most kNameMapMaxBytes; a link is followed)
// for the program open as `program_fd`: read, parsed by parse_name_map(), and refused unless its
// build ID is the program's (elf_build_id()), since a map of another build would name the wrong
// functions. Pass the running program's own file (the IDE's /proc/PID/exe), not the file now at
// its path, which an update may have replaced. Every error reads "Could not use the name map PATH:
// REASON", REASON the system's reason when it cannot be read, kNotRegularReason (regular_file.h)
// for what is not a regular file, and "it was made for another build of the program" for a stale
// map.
Result<NameMap> read_name_map(const std::string& map_path, int program_fd);

} // namespace vermilion
