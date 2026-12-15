// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The list of known projects: one line of state.ini for each, newest first, within its limits.

#include "project/project_list.h"

#include <glib.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "project/project_file.h"
#include "project/project_token.h"

namespace vermilion {
namespace {

// The line of a project, `TOKEN URI NAME`, or nothing when the token, the name or the path could
// not be read back: the path is not absolute, the name is not a project name, or the token is not a
// project token.
std::optional<std::string> project_line(const KnownProject& project) {
    if (!is_project_token(project.token) || !is_project_name(project.name)) {
        return std::nullopt;
    }
    g_autofree char* uri = g_filename_to_uri(project.path.c_str(), nullptr, nullptr);
    if (uri == nullptr) {
        return std::nullopt;
    }
    return project.token + " " + uri + " " + project.name;
}

// A project read from a line: its path from the URI, its token and its name left to put_first.
// Nothing when the line has no two spaces, or the URI cannot be read or names a host.
std::optional<KnownProject> project_from_line(const std::string& line) {
    const std::size_t first = line.find(' ');
    if (first == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t second = line.find(' ', first + 1);
    if (second == std::string::npos) {
        return std::nullopt;
    }
    const std::string uri = line.substr(first + 1, second - first - 1);
    g_autofree char* host = nullptr;
    g_autofree char* path = g_filename_from_uri(uri.c_str(), &host, nullptr);
    if (path == nullptr || host != nullptr) {
        return std::nullopt;
    }
    KnownProject project;
    project.path = path;
    project.token = line.substr(0, first);
    project.name = line.substr(second + 1);
    return project;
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

bool ProjectList::put_first(const KnownProject& project) {
    const std::optional<std::string> line = project_line(project);
    if (!line) {
        return false;
    }
    const KnownProject copy = project;
    std::vector<KnownProject> kept;
    for (const KnownProject& entry : entries_) {
        if (entry.path == copy.path || entry.token == copy.token) {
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

ProjectList load_projects(const SettingsFile& file, const char* group) {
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

void store_projects(const ProjectList& list, SettingsFile& file, const char* group) {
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

} // namespace vermilion
