// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One cleaning of the traces an encrypted project's files leave outside it (thumbnails, gvfs's
// notes, recently used files), in the person's folders, with gvfs's metadata daemon stopped first.

#pragma once

#include <string>
#include <vector>

#include "project/guard_protocol.h"

namespace vermilion {

class SystemdUser;

// How long gvfs's metadata daemon is waited for after it was asked to stop, before its files are
// deleted all the same.
inline constexpr int kGvfsStopWaitMs = 3000;

// The person's folders the traces are in.
struct TraceFolders {
    std::string cache_dir;   // XDG_CACHE_HOME: the thumbnails
    std::string data_dir;    // XDG_DATA_HOME: gvfs's notes and the recently used files
    std::string state_dir;   // XDG_STATE_HOME: the IDE's project list, for the login check
    std::string runtime_dir; // XDG_RUNTIME_DIR: gvfs's journals when the home folder is on NFS
    std::string home_dir;    // HOME: Flatpak programs' own thumbnails, in .var/app/*/cache
};

inline bool operator==(const TraceFolders& a, const TraceFolders& b) {
    return a.cache_dir == b.cache_dir && a.data_dir == b.data_dir && a.state_dir == b.state_dir &&
           a.runtime_dir == b.runtime_dir && a.home_dir == b.home_dir;
}

// The guard's own folders, as GLib resolves them from its environment.
TraceFolders own_trace_folders();

// The folders the IDE `ide` registered with (a user service's environment can lack the XDG_*_HOME
// the person set in their session), and the runtime and home folders of `own` (the guard's own:
// the IDE sends neither).
TraceFolders ide_trace_folders(const GuardIde& ide, const TraceFolders& own);

// What one cleaning is about.
struct TraceWork {
    TraceFolders folders;
    std::vector<std::string> prefixes; // the drives' URI prefixes (drive_uri_prefix())
    std::vector<std::string> fs_uuids; // the drives' file system UUIDs, for gvfs's notes
};

// What a cleaning did.
struct TraceReport {
    int removed = 0;     // thumbnails, gvfs files and recent items removed
    std::string message; // for the IDE when the recently used files could not be cleaned; or empty
};

// The words told to the IDE when the recently used files list could not be read or written back:
// the drive's items stay in it, and the person may clear it.
inline constexpr const char* kRecentNotCleanedMessage =
    "The list of recently used files could not be cleaned, so it may still name files of the "
    "encrypted project; clearing that list removes them.";

// Cleans what `work` names: when it holds a UUID, gvfs's metadata daemon (kGvfsMetadataUnit) is
// first stopped through `systemd` (when it is active, activating or reloading; null: not stopped)
// and waited for, also when it was stopping already, at most `stop_wait_ms`, until it is no longer
// active, activating, deactivating or reloading, so that it cannot write the deleted notes back;
// then the thumbnails (clean_thumbnails()), gvfs's files of each UUID (clean_gvfs_metadata()) and
// the recently used files (clean_recent_files()). A list that cannot be read or written back gives
// kRecentNotCleanedMessage; the rest goes on whatever fails. Call it once the drive is unmounted.
// It reads files and waits for the user manager: run it off the main loop. Two cleanings run at
// once and lose none of each other's removals (clean_recent_files()), and one held by a file on a
// mount that does not answer holds no other.
TraceReport clean_traces(const TraceWork& work, const SystemdUser* systemd,
                         int stop_wait_ms = kGvfsStopWaitMs);

} // namespace vermilion
