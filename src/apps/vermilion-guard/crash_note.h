// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The note the guard writes inside an encrypted project when the IDE crashed: its version, when it
// crashed, how long it ran, the signal, and its call stack named from the build's name map.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "project/crash_record.h"
#include "project/name_map.h"
#include "project/process_maps.h"

namespace vermilion {

// The notes' folder in the project's .vermilion folder, and how many notes it keeps.
inline constexpr const char* kCrashFolder = "crash";
inline constexpr int kCrashNotesKept = 10;

// The REASON when a link or a file stands where a folder on the note's path should be.
inline constexpr const char* kCrashNoteLinkReason = "a link or a file is where a folder should be";

// What the guard knows of an IDE that crashed. None of it was read from the IDE's memory: the
// record holds return addresses only, and the maps came with the IDE's registration.
struct CrashNote {
    std::string version;         // the IDE's version, as it registered
    std::int64_t started_us = 0; // when it started, in microseconds since the epoch (UTC)
    std::int64_t ended_us = 0;   // when the guard saw it end, the same way
    CrashRecord record{};        // the last whole record its crash pipe gave
    std::vector<MapsEntry> maps; // its memory maps at the registration
    std::string program;         // its executable's path, as the maps name it
    // The name map read for that executable at the registration; null when there was none.
    std::shared_ptr<const NameMap> names;
};

// The note's name, "YYYY-MM-DD_HH-MM-SS.txt", for a crash seen at `ended_us` (microseconds since
// the epoch), in local time.
std::string crash_note_name(std::int64_t ended_us);

// Whether `name` is a note's name as crash_note_name() makes them.
bool is_crash_note_name(std::string_view name);

// The note's text, one fact per line: the IDE's version, the local time of the crash with its
// offset from UTC, how long it ran ("unknown" when its start is not before its end), the signal,
// then one line per frame of the record, innermost first: the function and the offset into it when
// the frame lies in the program and the name map names it, else the file and the offset into it
// when the maps place it, else the bare address.
std::string crash_note_text(const CrashNote& note);

// Writes `text` as MOUNT/.vermilion/crash/`name` (mode 0600) and keeps only it and the
// kCrashNotesKept - 1 newest other notes there (by their names, which sort by time; the note just
// written is kept even when others are named later, as after a clock that was once wrong). The
// mount point and its .vermilion folder are opened without following a link and never made; the
// crash folder is made with mode 0700 when nothing has its name, and opened without following a
// link; the note goes through a temporary file renamed onto its name (write_folder_file()), so a
// link there is replaced, never written through, and old notes are deleted without following links.
// Call it before the drive is unmounted. An error reads "Could not write PATH: REASON", REASON
// kCrashNoteLinkReason for a link or a file on the way. With `device` not 0 the mount point and the
// project folder must be on that device (fstat of what was opened), else
// kCrashNoteNotOnDriveReason: a file system mounted over the drive's folder (the person's FUSE
// mount) would take the note outside the container.
inline constexpr const char* kCrashNoteNotOnDriveReason =
    "the encrypted project's folder there is not on its drive";
Status write_crash_note(const std::string& mount_point, const std::string& name,
                        const std::string& text, dev_t device = 0);

} // namespace vermilion
