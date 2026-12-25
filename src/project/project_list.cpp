// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The list of known projects: one line of state.ini for each, newest first, within its limits.

#include "project/project_list.h"

#include <glib.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "project/container_name.h"
#include "project/project_file.h"
#include "project/project_token.h"

namespace madder {
namespace {

// The beginning of an encrypted project's line.
constexpr const char* kEncryptedMark = "pvp ";

// The number that `count` digits of `text` from `at` write; -1 when one of them is not a digit.
int number_at(const std::string& text, std::size_t at, std::size_t count) {
    int number = 0;
    for (std::size_t i = at; i < at + count; ++i) {
        if (!g_ascii_isdigit(text[i])) {
            return -1;
        }
        number = number * 10 + (text[i] - '0');
    }
    return number;
}

// Whether `date` is a day of the calendar written YYYY-MM-DD.
bool is_list_date(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        return false;
    }
    const int year = number_at(date, 0, 4);
    const int month = number_at(date, 5, 2);
    const int day = number_at(date, 8, 2);
    return year >= 1 && month >= 1 && month <= 12 && day >= 1 &&
           g_date_valid_dmy(static_cast<GDateDay>(day), static_cast<GDateMonth>(month),
                            static_cast<GDateYear>(year));
}

// Whether `digest` is a key digest: 64 lower-case hexadecimal digits.
bool is_key_digest(const std::string& digest) {
    return digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// Whether the fields of `project`, but its path and token, can be written and read back.
bool has_its_fields(const KnownProject& project) {
    if (!project.encrypted()) {
        return is_project_name(project.name) && project.last_opened.empty() &&
               project.key_digest.empty();
    }
    return project.name.empty() && is_container_uuid(project.uuid) &&
           is_key_digest(project.key_digest) && is_list_date(project.last_opened) &&
           g_str_has_suffix(project.path.c_str(), kContainerSuffix.data());
}

// The line of a project, `TOKEN URI NAME` or `pvp TOKEN URI UUID DIGEST DATE`, or nothing when it
// could not be read back: the path is not absolute, the token is not a project token, or another
// field is not has_its_fields().
std::optional<std::string> project_line(const KnownProject& project) {
    if (!is_project_token(project.token) || !has_its_fields(project)) {
        return std::nullopt;
    }
    g_autofree char* uri = g_filename_to_uri(project.path.c_str(), nullptr, nullptr);
    if (uri == nullptr) {
        return std::nullopt;
    }
    if (project.encrypted()) {
        return std::string(kEncryptedMark) + project.token + " " + uri + " " + project.uuid + " " +
               project.key_digest + " " + project.last_opened;
    }
    return project.token + " " + uri + " " + project.name;
}

// The path of a file URI; empty, which put_first refuses, when it cannot be read or names a host.
std::string path_of_uri(const std::string& uri) {
    g_autofree char* host = nullptr;
    g_autofree char* path = g_filename_from_uri(uri.c_str(), &host, nullptr);
    return path == nullptr || host != nullptr ? std::string() : std::string(path);
}

// An encrypted project read from `pvp TOKEN URI UUID DIGEST DATE`, its fields left to put_first.
// Nothing unless the line has exactly six fields.
std::optional<KnownProject> encrypted_from_line(const std::string& line) {
    g_auto(GStrv) fields = g_strsplit(line.c_str(), " ", -1);
    if (g_strv_length(fields) != 6) {
        return std::nullopt;
    }
    return KnownProject{path_of_uri(fields[2]), "", fields[1], fields[3], fields[5], fields[4]};
}

// A project read from a line, its fields left to put_first: a line that begins with kEncryptedMark
// is an encrypted project's, any other one with two spaces a regular project's.
std::optional<KnownProject> project_from_line(const std::string& line) {
    if (g_str_has_prefix(line.c_str(), kEncryptedMark)) {
        return encrypted_from_line(line);
    }
    const std::size_t first = line.find(' ');
    if (first == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t second = line.find(' ', first + 1);
    if (second == std::string::npos) {
        return std::nullopt;
    }
    return KnownProject{path_of_uri(line.substr(first + 1, second - first - 1)),
                        line.substr(second + 1), line.substr(0, first)};
}

// The bytes a line takes in state.ini: its own bytes, one more for each backslash (a key file
// writes two), and two for its line feed.
std::size_t line_bytes(const std::string& line) {
    std::size_t backslashes = 0;
    for (const char c : line) {
        if (c == '\\') {
            ++backslashes;
        }
    }
    return line.size() + backslashes + 2;
}

} // namespace

const KnownProject* ProjectList::with_path(const std::string& path) const {
    for (const KnownProject& entry : entries_) {
        if (entry.path == path) {
            return &entry;
        }
    }
    return nullptr;
}

const KnownProject* ProjectList::with_uuid(const std::string& uuid) const {
    for (const KnownProject& entry : entries_) {
        if (entry.encrypted() && entry.uuid == uuid) {
            return &entry;
        }
    }
    return nullptr;
}

bool ProjectList::put_first(const KnownProject& project) {
    const std::optional<std::string> line = project_line(project);
    if (!line) {
        return false;
    }
    const KnownProject copy = project;
    std::vector<KnownProject> kept;
    for (const KnownProject& entry : entries_) {
        if (entry.path == copy.path || entry.token == copy.token ||
            (copy.encrypted() && entry.uuid == copy.uuid)) {
            continue;
        }
        kept.push_back(entry);
    }
    kept.insert(kept.begin(), copy);
    std::size_t total = 0;
    std::size_t keep = 0;
    for (const KnownProject& entry : kept) {
        const std::optional<std::string> entry_line = project_line(entry);
        if (!entry_line) {
            break;
        }
        const std::size_t bytes = line_bytes(*entry_line);
        if (keep >= kProjectLimit || total + bytes > kProjectListBytes) {
            break;
        }
        total += bytes;
        ++keep;
    }
    entries_.assign(kept.begin(), kept.begin() + keep);
    return true;
}

bool ProjectList::remove(const std::string& path) {
    std::size_t index = 0;
    while (index < entries_.size()) {
        if (entries_[index].path == path) {
            entries_.erase(entries_.begin() + index);
            return true;
        }
        ++index;
    }
    return false;
}

bool is_known_container(const ProjectList& list, const std::string& uuid,
                        const std::string& key_digest) {
    const KnownProject* entry = list.with_uuid(uuid);
    return entry != nullptr && entry->key_digest == key_digest;
}

std::string list_date_today() {
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char* date = g_date_time_format(now, "%Y-%m-%d");
    return date;
}

ProjectList load_projects(const vermilion::SettingsFile& file, const char* group) {
    const std::string text = file.get_string(group, kStateProjects, "");
    ProjectList list;
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    for (std::size_t i = lines.size(); i-- > 0;) {
        const std::optional<KnownProject> project = project_from_line(lines[i]);
        if (project) {
            list.put_first(*project);
        }
    }
    return list;
}

void store_projects(const ProjectList& list, vermilion::SettingsFile& file, const char* group) {
    std::string text;
    for (const KnownProject& entry : list.entries()) {
        const std::optional<std::string> line = project_line(entry);
        if (!line) {
            continue;
        }
        if (!text.empty()) {
            text += '\n';
        }
        text += *line;
    }
    file.set_string(group, kStateProjects, text);
}

} // namespace madder
