// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Projects made, checked and opened: the seal of user.vpf says which project it is of.

#include "project/project_open.h"

#include <glib.h>

#include <algorithm>
#include <cerrno>
#include <optional>
#include <utility>
#include <vector>

#include "project/project_folder.h"
#include "project/project_token.h"
#include "project/user_seal.h"
#include "project/xml_messages.h"

namespace vermilion {

namespace {

Result<ProjectFile> read_project(const ProjectFolder& folder) {
    const std::string path = folder.path_of(kProjectFileName);
    const FolderBytes found = folder.read(kProjectFileName, kProjectLimits.max_bytes);
    switch (found.state) {
    case FolderRead::Read:
        return parse_project_file(found.bytes, path);
    case FolderRead::Refused:
        return Result<ProjectFile>::err(Error{found.message});
    case FolderRead::Missing:
        break;
    }
    return Result<ProjectFile>::err(Error{xml_read_message(path, g_strerror(ENOENT))});
}

// Whether `path` leads to the project opened as `folder`: someone who moves a project may leave a
// link to it in its old place.
bool leads_to(const std::string& path, const ProjectFolder& folder) {
    const Result<ProjectFolder> there = ProjectFolder::open(path);
    return there.is_ok() && there.value().project() == folder.project();
}

// The number an opened project is known by, and where it was when it has moved.
struct KnownBy {
    std::string token;
    std::string moved_from;
};

// The project of `list` whose number the file `name` of `folder` is sealed with, or nullptr.
const KnownProject* sealed_by(const ProjectFolder& folder, const char* name,
                              const ProjectList& list) {
    const FolderBytes found = folder.read(name, kUserLimits.max_bytes);
    const std::optional<FileSeal> seal = find_seal(found.bytes);
    if (!seal.has_value()) {
        return nullptr;
    }
    const std::vector<KnownProject>& known = list.entries();
    const auto it = std::find_if(known.begin(), known.end(), [&seal](const KnownProject& project) {
        return is_sealed_by(*seal, project.token);
    });
    return it == known.end() ? nullptr : &*it;
}

// Steps 1 to 3 of open_project(); an empty token when the project is not known.
KnownBy known_by(const ProjectFolder& folder, const ProjectList& list) {
    const KnownProject* here = list.with_path(folder.project());
    const KnownProject* moved = nullptr;
    for (const char* name : {kUserFileName, kUserBackupName}) {
        const KnownProject* known = sealed_by(folder, name, list);
        if (known == nullptr) {
            continue;
        }
        if (known == here) {
            return {here->token, std::string()};
        }
        if (moved == nullptr && (project_is_gone(known->path) || leads_to(known->path, folder))) {
            moved = known;
        }
    }
    if (moved != nullptr) {
        return {moved->token, moved->path};
    }
    return {here == nullptr ? std::string() : here->token, std::string()};
}

} // namespace

Status create_project(const std::string& folder, const std::string& name) {
    const Result<std::string> text = project_file_text(name);
    if (!text.is_ok()) {
        return Status::err(text.error());
    }
    const Result<ProjectFolder> made = ProjectFolder::create(folder);
    if (!made.is_ok()) {
        return Status::err(made.error());
    }
    if (made.value().holds(kProjectFileName)) {
        return Status::err(
            folder_write_error(made.value().path_of(kProjectFileName), g_strerror(EEXIST)));
    }
    const Status ignored = ensure_ignore_file(made.value());
    if (!ignored.is_ok()) {
        return ignored;
    }
    return made.value().write(kProjectFileName, text.value(), FolderWrite::NewOnly);
}

Result<ProjectFile> check_project(const std::string& folder) {
    const Result<ProjectFolder> opened = ProjectFolder::open(folder);
    if (!opened.is_ok()) {
        return Result<ProjectFile>::err(opened.error());
    }
    return read_project(opened.value());
}

Result<OpenedProject> open_project(const std::string& folder, ProjectList& list,
                                   const KeySources& sources) {
    const Result<ProjectFolder> opened = ProjectFolder::open(folder);
    if (!opened.is_ok()) {
        return Result<OpenedProject>::err(opened.error());
    }
    const ProjectFolder& files = opened.value();
    Result<ProjectFile> file = read_project(files);
    if (!file.is_ok()) {
        return Result<OpenedProject>::err(file.error());
    }
    OpenedProject project;
    project.path = files.project();
    project.file = std::move(file).value();
    KnownBy known = known_by(files, list);
    project.token = std::move(known.token);
    project.moved_from = std::move(known.moved_from);
    if (project.token.empty()) {
        project.token = make_project_token(sources).value_or(std::string());
    }
    if (project.token.empty()) {
        project.keeps = false;
        return Result<OpenedProject>::ok(std::move(project));
    }
    project.keeps = files.writable();
    project.user = load_user(files, project.token);
    list.put_first({project.path, project.file.name, project.token});
    return Result<OpenedProject>::ok(std::move(project));
}

} // namespace vermilion
