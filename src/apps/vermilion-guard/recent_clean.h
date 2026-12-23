// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The list of recently used files that GTK programs keep, cleaned of an encrypted project's files
// at its lock: each item names a file by its full path, outside the container.

#pragma once

#include <sys/types.h>

#include <functional>
#include <string>
#include <vector>

#include "core/result.h"

namespace vermilion {

// The list's name in the person's XDG_DATA_HOME, and the largest list looked at.
inline constexpr const char* kRecentFilesName = "recently-used.xbel";
inline constexpr off_t kLargestRecentFiles = 8 * 1024 * 1024;

// The REASON of "Could not read PATH: REASON" when GLib cannot read the list (GLib's own words
// would quote the file).
inline constexpr const char* kRecentFilesUnreadReason =
    "it is not a list of recently used files that GLib can read";

// Whether the file that `uri` names is one of the drive's.
using UriTest = std::function<bool(const std::string& uri)>;

// Removes from `data_dir`/kRecentFilesName every item that `is_the_drives` picks, and returns how
// many it removed. The list is opened without following a link or waiting, and passed over (0)
// when it is missing, a link, not a regular file, empty or larger than kLargestRecentFiles. It is
// read and written through GLib's GBookmarkFile, as GTK does, and written back
// (write_folder_file(), Personal: mode 0600, as GTK makes it) only when an item was removed, so a
// list with none of the drive's files is left byte for byte. GTK programs that run read the list
// again when it changes. The items are picked first: the test may look at links, and wait for good
// on a mount that does not answer. Only then does it take the lock that lets one cleaning at a
// time change the list in this process, read the list again, and remove exactly the items picked
// that it still has: nothing but the list is touched under the lock, so a cleaning that waits
// holds no other (R3-5). Errors: "Could not read PATH: REASON" (REASON kRecentFilesUnreadReason
// when GLib cannot read it), or write_folder_file()'s.
Result<int> clean_recent_files(const std::string& data_dir, const UriTest& is_the_drives);

// The same for the items whose URI is under one of `uri_prefixes` (uri_is_under_any(), links
// looked at only in `home` and the drives' mount bases).
Result<int> clean_recent_files(const std::string& data_dir,
                               const std::vector<std::string>& uri_prefixes,
                               const std::string& home);

} // namespace vermilion
