// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A process's memory maps as /proc/PID/maps lists them, and the file and offset of an address in
// them, so that a crash's return addresses can be named with the program's name map.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace vermilion {

// One line of /proc/PID/maps.
struct MapsEntry {
    std::uint64_t start = 0;  // the first address
    std::uint64_t end = 0;    // the address past the last
    std::string perms;        // four letters, such as "r-xp"
    std::uint64_t offset = 0; // where in the file the map starts
    std::uint32_t dev_major = 0;
    std::uint32_t dev_minor = 0;
    std::uint64_t inode = 0; // 0 for a map of no file
    std::string path;        // as listed, spaces kept, without " (deleted)"; may be empty
    bool deleted = false;    // the kernel added " (deleted)": the file has gone from its folder
};

// Where an address lies in a file.
struct MapsLocation {
    std::string path;
    bool deleted = false;
    std::uint64_t offset = 0; // the address less the file's load base
};

// The entries of `text`, as /proc/PID/maps writes it: each line "START-END PERMS OFFSET MAJ:MIN
// INODE", the numbers in hex but the inode in decimal, then, after spaces, the path or a name such
// as "[heap]", which may hold spaces and may end in " (deleted)". The last line may end without a
// newline. A line in any other form is refused, with an error reading "Could not read the memory
// maps: line N is not in the kernel's form"; nothing from the line is quoted.
Result<std::vector<MapsEntry>> parse_process_maps(std::string_view text);

// The file and offset of `address`: the map holding it must be of a file (an inode other than 0
// and a path that starts with "/", not a name such as "[vdso]"), and the offset is from the file's
// load base, the start of its map with file offset 0 (the same path, device and inode) nearest
// below the address. That is the offset nm prints for a position-independent program, as the
// IDE is. None for an address in no map, in a map of no file, or in a file with no map at offset
// 0 below it.
std::optional<MapsLocation> locate(const std::vector<MapsEntry>& maps, std::uint64_t address);

} // namespace vermilion
