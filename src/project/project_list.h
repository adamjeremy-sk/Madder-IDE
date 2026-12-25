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

// A project of the list: a regular one (no uuid), or an encrypted one, whose name never leaves its
// container (M3.2b).
struct KnownProject {
    // Where the project really is, as an absolute native path, not necessarily UTF-8: a regular
    // project's folder (ProjectFolder::project()), an encrypted project's .madder file
    // (ContainerFile::path()).
    std::string path;
    std::string name;      // a regular project's name when it was last opened (is_project_name())
    std::string token;     // its secret number (project_token.h)
    std::string uuid = {}; // an encrypted project's container UUID (is_container_uuid())
    // The local date an encrypted project was last opened, "YYYY-MM-DD" (list_date_today()).
    std::string last_opened = {};
    // An encrypted project's LuksHeader::key_digest: 64 lower-case hexadecimal digits that only a
    // container with its volume key can carry and still open.
    std::string key_digest = {};

    bool encrypted() const { return !uuid.empty(); }
};

inline bool operator==(const KnownProject& a, const KnownProject& b) {
    return a.path == b.path && a.name == b.name && a.token == b.token && a.uuid == b.uuid &&
           a.last_opened == b.last_opened && a.key_digest == b.key_digest;
}

// The list, newest first. No two entries have the same path, the same token or the same uuid.
class ProjectList {
public:
    const std::vector<KnownProject>& entries() const { return entries_; }

    // The entry with this path; nullptr when there is none. The pointer holds until the list
    // changes.
    const KnownProject* with_path(const std::string& path) const;

    // The encrypted entry with this container UUID; nullptr when there is none. The pointer holds
    // until the list changes.
    const KnownProject* with_uuid(const std::string& uuid) const;

    // Puts `project` first, taking the place of any entry with its path, its token or its uuid.
    // The entries at the end are dropped while there are more than kProjectLimit or they take more
    // than kProjectListBytes. False, and nothing changes, for an entry that state.ini could not
    // give back: a path that is not absolute, a token that is not is_project_token(); for a
    // regular project a name that is not is_project_name(), a date or a key digest; for an
    // encrypted one a name, a path that does not end in ".madder", a uuid that is not
    // is_container_uuid(), a key digest that is not 64 lower-case hexadecimal digits or a date
    // that is not a day of the calendar written "YYYY-MM-DD".
    bool put_first(const KnownProject& project);

    // Takes the entry with this path out; false when there is none.
    bool remove(const std::string& path);

private:
    std::vector<KnownProject> entries_;
};

// Whether the list has an encrypted entry with the container UUID `uuid` and the key digest
// `key_digest` (LuksHeader::key_digest), so the container is not one this computer has never seen
// (a renamed or moved file is still known). The UUID alone would not do: it is in the clear in
// the file's header, and its first eight digits name the file and the drive, so a container
// someone else made can carry a known one. The key digest can be copied too, but then the
// container opens with no key: it holds the digest of another volume key than its own.
bool is_known_container(const ProjectList& list, const std::string& uuid,
                        const std::string& key_digest);

// Today's local date as an encrypted entry's last_opened: "YYYY-MM-DD".
std::string list_date_today();

// Reads the list kept in `group` of `file` (already load()ed): one project per line, a regular one
// as its token, its folder's file URI and its name, an encrypted one as "pvp", its token, its
// file's URI, its uuid, its key digest and its date, with one space between them (a token is never
// "pvp"). A line of another form is dropped (an encrypted line without its key digest, as step 9
// wrote it, included), and so is one whose path, token or uuid an earlier line has. A missing key
// gives an empty list.
ProjectList load_projects(const SettingsFile& file, const char* group);

// Remembers `list` in `group` of `file` (set_string; the caller calls save()).
void store_projects(const ProjectList& list, SettingsFile& file, const char* group);

} // namespace vermilion
