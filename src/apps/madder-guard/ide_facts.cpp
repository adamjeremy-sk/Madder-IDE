// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// An IDE's facts for its crash notes, read at its registration off the main loop.

#include "apps/madder-guard/ide_facts.h"

#include <glib.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include "apps/madder-guard/drive_users.h"
#include "project/madder_program.h"

namespace madder {

namespace {

// The path of the mapped file that is `info`, the executable; empty when no map is of it.
std::string program_of(const std::vector<MapsEntry>& maps, const struct stat& info) {
    const MapsEntry* by_inode = nullptr;
    for (const MapsEntry& entry : maps) {
        if (entry.inode != info.st_ino || entry.deleted || entry.path.empty() ||
            entry.path.front() != '/') {
            continue;
        }
        if (makedev(entry.dev_major, entry.dev_minor) == info.st_dev) {
            return entry.path;
        }
        by_inode = by_inode != nullptr ? by_inode : &entry;
    }
    return by_inode != nullptr ? by_inode->path : std::string();
}

// When the process `pid` started, in microseconds since the epoch; 0 when it cannot be read.
std::int64_t start_of(const std::optional<ProcStat>& stat) {
    const long ticks = ::sysconf(_SC_CLK_TCK);
    struct timespec boot {};
    if (!stat || ticks <= 0 || ::clock_gettime(CLOCK_BOOTTIME, &boot) != 0) {
        return 0;
    }
    const std::int64_t since_boot_us = std::int64_t{boot.tv_sec} * 1000000 + boot.tv_nsec / 1000;
    const auto started_after_boot_us =
        static_cast<std::int64_t>(stat->start_time / static_cast<std::uint64_t>(ticks)) * 1000000;
    return g_get_real_time() - (since_boot_us - started_after_boot_us);
}

} // namespace

bool is_regular_file(int fd) {
    struct stat info {};
    return fd >= 0 && ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode);
}

std::vector<std::string> name_map_places(const std::string& program) {
    const std::size_t slash = program.rfind('/');
    if (slash == std::string::npos || slash + 1 == program.size()) {
        return {};
    }
    const std::string folder = program.substr(0, slash);
    const std::string name = program.substr(slash + 1) + ".names";
    return {folder + "/" + name, folder + "/../share/" + kMadderFolder + "/" + name};
}

IdeFacts read_ide_facts(int exe, const std::string& maps_text, pid_t pid,
                        const std::string& proc_root) {
    IdeFacts facts;
    const std::optional<ProcStat> stat = read_proc_stat(proc_root, pid);
    facts.started_us = start_of(stat);
    facts.start_time = stat ? stat->start_time : 0;
    Result<std::vector<MapsEntry>> maps = parse_process_maps(maps_text);
    struct stat info {};
    if (!maps || ::fstat(exe, &info) != 0) {
        return facts;
    }
    facts.maps = std::move(maps).value();
    facts.program = program_of(facts.maps, info);
    for (const std::string& place : name_map_places(facts.program)) {
        Result<NameMap> names = read_name_map(place, exe);
        if (names) {
            facts.names = std::make_shared<const NameMap>(std::move(names).value());
            break;
        }
    }
    return facts;
}

} // namespace madder
