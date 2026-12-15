// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The projects this person has opened, newest first, as the Projects window and Recent Projects
// show them, and how state.ini keeps them.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/settings_file.h"

namespace vermilion {

// The key in state.ini, in the program's group (a name never changes).
inline constexpr const char* kStateProjects = "projects";

// The most projects kept, and the most bytes they take in state.ini: a state.ini over
// kSettingsFileLimit is refused whole, with the tabs and recent files of both editors, so the list
// stays well inside it whatever the length of its paths.
inline constexpr std::size_t kProjectLimit = 200;
inline constexpr std::size_t kProjectListBytes = 128 * 1024;

struct KnownProject {
    // The project's folder where it really is (ProjectFolder::project()): an absolute native path,
    // not necessarily UTF-8.
    std::string path;
    std::string name;  // its name when it was last opened (is_project_name())
    std::string token; // its secret number (project_token.h)
};

inline bool operator==(const KnownProject& a, const KnownProject& b) {
    return a.path == b.path && a.name == b.name && a.token == b.token;
}

// The list, newest first. No two entries have the same path or the same token.
class ProjectList {
public:
    const std::vector<KnownProject>& entries() const { return entries_; }

    // The entry with this path; nullptr when there is none. The pointer holds until the list
    // changes.
    const KnownProject* with_path(const std::string& path) const;

    // Puts `project` first, taking the place of any entry with its path or its token. The entries
    // at the end are dropped while there are more than kProjectLimit or they take more than
    // kProjectListBytes. False, and nothing changes, for an entry that state.ini could not give
    // back: a path that is not absolute, a name that is not is_project_name(), a token that is not
    // is_project_token().
    bool put_first(const KnownProject& project);

    // Takes the entry with this path out; false when there is none.
    bool remove(const std::string& path);

private:
    std::vector<KnownProject> entries_;
};

// Reads the list kept in `group` of `file` (already load()ed): one project per line, its token, its
// folder's file URI and its name with one space between them. A line of another form is dropped,
// and so is one whose path or token an earlier line has. A missing key gives an empty list.
ProjectList load_projects(const SettingsFile& file, const char* group);

// Remembers `list` in `group` of `file` (set_string; the caller calls save()).
void store_projects(const ProjectList& list, SettingsFile& file, const char* group);

} // namespace vermilion
