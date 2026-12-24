// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The file tabs open at the last quit: collected at the quit and kept in state.ini.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/settings_file.h"

namespace vermilion {

// The names in state.ini (a name never changes). Each program keeps its tabs in a group of its
// own, named as its recovery folder: "light" (recovery_program_name), later "ide".
inline constexpr const char* kStateTabs = "tabs";     // the files' URIs, one per line
inline constexpr const char* kStateActive = "active"; // the place of the active line, from 0

// $XDG_STATE_HOME/vermilion/state.ini (g_get_user_state_dir()).
std::string default_state_path();

// The file tabs of one window, in tab order.
struct LastTabs {
    // Absolute native paths, as the file system names them (not necessarily UTF-8).
    std::vector<std::string> paths;
    // The place of the active tab in `paths`; 0 when `paths` is empty.
    std::size_t active = 0;
};

inline bool operator==(const LastTabs& a, const LastTabs& b) {
    return a.paths == b.paths && a.active == b.active;
}

inline bool operator!=(const LastTabs& a, const LastTabs& b) {
    return !(a == b);
}

// The tabs to keep at a quit. `order` holds the ids of the tabs as they were when the quit
// started; `list` is the document list when the quit is confirmed (a tab saved during the quit
// then has its file). The result holds the path of every id in `order` that is in `list` with a
// path, in the order of `order`; `active` is the place of `active_id` among them, or 0 when
// `active_id` is empty or not one of them (an untitled tab, say).
LastTabs collect_last_tabs(const std::vector<DocumentId>& order,
                           std::optional<DocumentId> active_id, const DocumentList& list);

// The ids to keep at a quit: `started`, the tabs as they were when the quit started, and the tabs
// of `now` that have opened since (a file on a slow share that came while a question was up), each
// after the tab it stands behind now.
std::vector<DocumentId> order_at_quit(const std::vector<DocumentId>& started,
                                      const std::vector<DocumentId>& now);

// Puts `path`, a tab of the last quit that has not come back (its share did not answer; LB-31),
// into `tabs` at its place among the tabs of `batch`, the last quit's in order
// (core/batch_place.h), so that the next start tries it again. The active tab stays the same one.
// Nothing when it is there.
void keep_waiting_tab(LastTabs& tabs, const std::vector<std::string>& batch,
                      const std::string& path);

// Makes the tab of `path` the active one; nothing when it is not there.
void make_active(LastTabs& tabs, const std::string& path);

// The tabs of a quit that came before the last quit's tabs were reopened: `stored`, which would be
// lost otherwise, with its active tab, then those of `tabs` that are not among them.
LastTabs after_stored_tabs(const LastTabs& stored, const LastTabs& tabs);

// Reads the tabs kept in `group` of `file` (already load()ed). kStateTabs holds one URI per line;
// a line that g_filename_from_uri accepts and that names no host gives its path, and any other
// line (an empty one included) is dropped. kStateActive is the place of the active line among all
// the lines; when it is missing, not a number, out of range or the place of a dropped line, the
// first path is active (0). A missing group or a file that is Missing or Damaged gives no paths.
LastTabs load_last_tabs(const SettingsFile& file, const char* group);

// Remembers `tabs` in `group` of `file` (set_string, set_int; the caller calls save()), replacing
// what the group held: kStateTabs gets the paths' URIs (g_filename_to_uri) joined by line feeds,
// with no line feed after the last; a path that has no URI (a relative one, say) is left out.
// kStateActive gets the place of the active path among the lines written, or 0 when that path was
// left out or `tabs.active` is out of range. No paths give an empty kStateTabs and 0.
void store_last_tabs(const LastTabs& tabs, SettingsFile& file, const char* group);

} // namespace vermilion
