// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the guard reads at an IDE's registration for its crash notes: its memory maps, its
// program's path and name map, and when it started.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "project/name_map.h"
#include "project/process_maps.h"

namespace vermilion {

// What a crash note of the IDE needs, read once at its registration.
struct IdeFacts {
    std::vector<MapsEntry> maps; // its maps as it registered them; empty when they were refused
    std::string program;         // its executable's path, as the maps name it; empty when unknown
    std::shared_ptr<const NameMap> names; // its program's name map; null when none was found
    std::int64_t started_us = 0;  // when it started, in microseconds since the epoch; 0 unknown
    std::uint64_t start_time = 0; // the same as the kernel counts it (field 22 of its stat)
};

// Whether the descriptor `fd` is open on a regular file (fstat() of a descriptor already open
// never waits): the executable that Register carries must be one.
bool is_regular_file(int fd);

// Where the name map of the program at `program` may be, in order: beside it, as NAME.names, then
// in ../share/vermilion/ from its folder, where an install puts it. Pure.
std::vector<std::string> name_map_places(const std::string& program);

// Reads the facts of the IDE `pid` (blocking: the files may sit on a slow file system, so run it
// off the main loop): the maps text it registered (parse_process_maps()); in them, the mapped file
// that `exe` (its executable's descriptor, fstat()ed) is, by its device and inode, or by its inode
// alone where the maps give another device number (btrfs); that program's name map at the first
// of name_map_places() whose build ID is the executable's (read_name_map()); and its start time
// from `proc_root`/PID/stat, which a process that turned dumping off still shows. Each fact that
// cannot be read is left empty. It does not close `exe`.
IdeFacts read_ide_facts(int exe, const std::string& maps_text, pid_t pid,
                        const std::string& proc_root = "/proc");

} // namespace vermilion
