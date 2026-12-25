// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The files of File > Open Recent: the list, its place in state.ini and the texts it shows.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/open_arguments.h"
#include "core/settings_file.h"

namespace vermilion {

// The name in state.ini (a name never changes). Each program keeps its list in its own group, the
// one that holds its tabs of the last quit (core/last_tabs.h): the files' URIs, one per line,
// newest first.
inline constexpr const char* kStateRecent = "recent";

// The most files the list holds.
inline constexpr std::size_t kRecentLimit = 6;

// The recent files, newest first: absolute native paths (not necessarily UTF-8), each one at most
// once and never empty, at most kRecentLimit of them. Paths are compared as they are written, as
// DocumentList::find_by_path compares them.
class RecentFiles {
public:
    RecentFiles() = default;

    // `paths` in their order, without an empty path, without a path that came earlier, and
    // without what is left after the first kRecentLimit.
    explicit RecentFiles(const std::vector<std::string>& paths);

    const std::vector<std::string>& paths() const { return paths_; }
    bool empty() const { return paths_.empty(); }

    // Puts `path` at the top: where it was before it is removed, and the list is cut to
    // kRecentLimit. False, and nothing changes, when `path` is empty or already at the top.
    bool add(const std::string& path);

    // Takes `path` out; false when it is not in the list.
    bool remove(const std::string& path);

    // Empties the list; false when it was empty.
    bool clear();

private:
    std::vector<std::string> paths_;
};

inline bool operator==(const RecentFiles& a, const RecentFiles& b) {
    return a.paths() == b.paths();
}

inline bool operator!=(const RecentFiles& a, const RecentFiles& b) {
    return !(a == b);
}

// Reads the list kept in `group` of `file` (already load()ed). kStateRecent holds one URI per line;
// a line that recent_path() turns into a path gives that path, and any other line (an empty one
// included) is dropped; the result is a RecentFiles of those paths in their order, so a path that
// came earlier and the paths after the first kRecentLimit are dropped too. A missing group or key,
// or a file that is Missing or Damaged, gives an empty list.
RecentFiles load_recent(const SettingsFile& file, const char* group);

// Remembers `list` in `group` of `file` (set_string; the caller calls save()), replacing what
// kStateRecent held: the paths' URIs (g_filename_to_uri) joined by line feeds, with no line feed
// after the last; a path that has no URI (a relative one, say) is left out. An empty list gives an
// empty value. The group's other keys (the tabs) are not touched.
void store_recent(const RecentFiles& list, SettingsFile& file, const char* group);

// One entry of the Open Recent menu.
struct RecentEntry {
    // The file's name as its tab shows it (g_filename_display_basename: a byte that is not UTF-8
    // shows as U+FFFD), with every underscore doubled, so that the menu shows the underscore and
    // makes no access key of it.
    std::string label;
    // The file's URI (g_filename_to_uri), which the menu item carries.
    std::string uri;
};

// The entries of `list`, in its order; a path that has no URI has no entry.
std::vector<RecentEntry> recent_entries(const RecentFiles& list);

// The local path an entry's URI names: the path g_filename_from_uri gives when it accepts `uri`
// and finds no host in it; nothing for any other text (another scheme, "file://host/...", a
// relative name, an empty text).
std::optional<std::string> recent_path(const std::string& uri);

// The status line for a file of the list that is gone, and the detail of the message when a file
// chosen to open is not a regular file (ui/file_opener.cpp), naming it by its full path as
// g_filename_display_name shows it, in the command line's words (core/open_arguments.h):
// Missing "/home/me/notes.txt does not exist", Directory "/home/me/old is a directory, not a file",
// Other "/home/me/pipe is not a regular file"; File gives an empty text.
std::string recent_gone_message(const std::string& path, PathKind kind);

// The status line when the list cannot be written: "Could not keep the recent files: " and
// `error`.
std::string recent_write_failed_message(const std::string& error);

} // namespace vermilion
