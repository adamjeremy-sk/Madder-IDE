// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Places in a project: realpath() decides what is inside, and the name a file was reached by stays
// when it leads to the same file.

#include "project/project_places.h"

#include <glib.h>
#include <sys/stat.h>

#include <cerrno>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace madder {

namespace {

// The real path of a path, or nothing when realpath() gives none.
std::optional<std::string> real_of(const std::string& path) {
    const std::unique_ptr<char, decltype(&std::free)> real(::realpath(path.c_str(), nullptr),
                                                           &std::free);
    if (!real) {
        return std::nullopt;
    }
    return std::string(real.get());
}

// Whether nothing is at a path: stat fails with ENOENT or ENOTDIR.
bool nothing_at(const std::string& path) {
    struct stat st;
    if (::stat(path.c_str(), &st) == 0) {
        return false;
    }
    const int err = errno;
    return err == ENOENT || err == ENOTDIR;
}

// The real path of a path, or, for a path where nothing is, the real path of its folder with its
// name added. Nothing when realpath() fails although something is there (a path too long once its
// links are resolved, a deleted file of /proc, a folder without permission), or when its folder
// cannot be found.
std::optional<std::string> real_or_gone(const std::string& path) {
    const std::optional<std::string> real = real_of(path);
    if (real) {
        return real;
    }
    if (!nothing_at(path)) {
        return std::nullopt;
    }
    g_autofree char* dir = g_path_get_dirname(path.c_str());
    g_autofree char* base = g_path_get_basename(path.c_str());
    const std::optional<std::string> dir_real = real_of(dir);
    if (!dir_real) {
        return std::nullopt;
    }
    std::string joined = *dir_real;
    if (joined.empty() || joined.back() != '/') {
        joined += '/';
    }
    joined += base;
    return joined;
}

// The start of every path inside a project: the project with a `/` at its end, or `/` alone for
// the project `/`.
std::string start_of(const std::string& project) {
    if (project == "/" || project.empty()) {
        return "/";
    }
    if (project.back() == '/') {
        return project;
    }
    return project + "/";
}

// What follows that start in a path, or nothing when the path does not begin with it or nothing
// follows.
std::optional<std::string> after(const std::string& start, const std::string& path) {
    if (path.size() <= start.size()) {
        return std::nullopt;
    }
    if (path.compare(0, start.size(), start) != 0) {
        return std::nullopt;
    }
    return path.substr(start.size());
}

} // namespace

std::optional<std::string> place_in_project(const std::string& project, const std::string& path) {
    const std::string start = start_of(project);
    const std::optional<std::string> real = real_or_gone(path);
    if (!real) {
        return std::nullopt;
    }
    const std::optional<std::string> place = after(start, *real);
    if (!place) {
        return std::nullopt;
    }
    // The name it was reached by is kept when it lies in the project and leads to the same file.
    g_autofree char* canonical = g_canonicalize_filename(path.c_str(), "/");
    const std::optional<std::string> named_place = after(start, canonical);
    const std::optional<std::string> named_real = real_or_gone(canonical);
    if (named_place && named_real && *named_real == *real) {
        return named_place;
    }
    return place;
}

PlaceKind look_at_place(const std::string& project, const std::string& place) {
    const std::string start = start_of(project);
    const std::string joined = start + place;
    const std::optional<std::string> real = real_of(joined);
    if (!real) {
        return nothing_at(joined) ? PlaceKind::Missing : PlaceKind::Outside;
    }
    if (*real == project) {
        return PlaceKind::Inside;
    }
    return after(start, *real) ? PlaceKind::Inside : PlaceKind::Outside;
}

UserFile remember_places(const std::string& project, const vermilion::LastTabs& tabs,
                         const std::vector<std::string>& folders, const std::string& token) {
    UserFile file;
    file.token = token;
    for (std::size_t i = 0; i < tabs.paths.size(); ++i) {
        const std::optional<std::string> place = place_in_project(project, tabs.paths[i]);
        if (!place) {
            continue;
        }
        if (i == tabs.active) {
            file.active = file.tabs.size();
        }
        file.tabs.push_back(*place);
    }
    for (const std::string& folder : folders) {
        const std::optional<std::string> place = place_in_project(project, folder);
        if (place) {
            file.folders.push_back(*place);
        }
    }
    return file;
}

vermilion::LastTabs remembered_tabs(const std::string& project, const UserFile& file) {
    vermilion::LastTabs tabs;
    for (std::size_t i = 0; i < file.tabs.size(); ++i) {
        if (look_at_place(project, file.tabs[i]) == PlaceKind::Outside) {
            continue;
        }
        if (file.active == i) {
            tabs.active = tabs.paths.size();
        }
        tabs.paths.push_back(start_of(project) + file.tabs[i]);
    }
    return tabs;
}

std::vector<std::string> remembered_folders(const std::string& project, const UserFile& file) {
    std::vector<std::string> folders;
    const std::string start = start_of(project);
    for (const std::string& place : file.folders) {
        if (look_at_place(project, place) != PlaceKind::Inside) {
            continue;
        }
        const std::string joined = start + place;
        struct stat st;
        if (::stat(joined.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            folders.push_back(joined);
        }
    }
    return folders;
}

} // namespace madder
