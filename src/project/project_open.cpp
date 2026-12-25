// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Projects made, checked and opened: the seal of user.xml says which project it is of.

#include "project/project_open.h"

#include <glib.h>

#include <algorithm>
#include <cerrno>
#include <optional>
#include <utility>
#include <vector>

#include "project/container_session.h"
#include "project/folder_write.h"
#include "project/project_folder.h"
#include "project/project_token.h"
#include "project/user_seal.h"
#include "project/xml_messages.h"

namespace madder {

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

// The regular project of `list` whose number the file `name` of `folder` is sealed with, or
// nullptr.
const KnownProject* sealed_by(const ProjectFolder& folder, const char* name,
                              const ProjectList& list) {
    const FolderBytes found = folder.read(name, kUserLimits.max_bytes);
    const std::optional<FileSeal> seal = find_seal(found.bytes);
    if (!seal.has_value()) {
        return nullptr;
    }
    const std::vector<KnownProject>& known = list.entries();
    const auto it = std::find_if(known.begin(), known.end(), [&seal](const KnownProject& project) {
        return !project.encrypted() && is_sealed_by(*seal, project.token);
    });
    return it == known.end() ? nullptr : &*it;
}

// Steps 1 to 3 of open_project(); an empty token when the project is not known. The list's
// encrypted projects are never taken for this one.
KnownBy known_by(const ProjectFolder& folder, const ProjectList& list) {
    const KnownProject* here = list.with_path(folder.project());
    if (here != nullptr && here->encrypted()) {
        here = nullptr;
    }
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

// The project in `files`, its project.xml read; no number yet.
Result<OpenedProject> start_open(const ProjectFolder& files) {
    Result<ProjectFile> file = read_project(files);
    if (!file.is_ok()) {
        return Result<OpenedProject>::err(file.error());
    }
    OpenedProject project;
    project.path = files.project();
    project.file = std::move(file).value();
    return Result<OpenedProject>::ok(std::move(project));
}

// create_project() once the folder may hold a project.
Status make_project(const std::string& folder, const std::string& name) {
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

} // namespace

Status create_project(const std::string& folder, const std::string& name,
                      const vermilion::KernelView& kernel) {
    if (vermilion::encrypted_place(folder, kernel)) {
        return Status::err(folder_write_error(folder, kInsideEncryptedReason));
    }
    return make_project(folder, name);
}

Status create_encrypted_project(const ContainerSession& session, const std::string& name) {
    return make_project(session.mount_point(), name);
}

Result<ProjectFile> check_project(const std::string& folder) {
    const Result<ProjectFolder> opened = ProjectFolder::open(folder);
    if (!opened.is_ok()) {
        return Result<ProjectFile>::err(opened.error());
    }
    return read_project(opened.value());
}

Result<OpenedProject> open_project(const std::string& folder, ProjectList& list,
                                   const vermilion::KeySources& sources,
                                   const vermilion::KernelView& kernel) {
    if (vermilion::encrypted_place(folder, kernel)) {
        return Result<OpenedProject>::err(
            Error{"Could not open " + folder + ": " + kInsideEncryptedReason});
    }
    const Result<ProjectFolder> opened = ProjectFolder::open(folder);
    if (!opened.is_ok()) {
        return Result<OpenedProject>::err(opened.error());
    }
    const ProjectFolder& files = opened.value();
    Result<OpenedProject> started = start_open(files);
    if (!started.is_ok()) {
        return started;
    }
    OpenedProject project = std::move(started).value();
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

Result<OpenedProject> open_encrypted_project(const ContainerSession& session,
                                             const std::string& token) {
    const Result<ProjectFolder> opened = ProjectFolder::open(session.mount_point());
    if (!opened.is_ok()) {
        return Result<OpenedProject>::err(opened.error());
    }
    Result<OpenedProject> started = start_open(opened.value());
    if (started.is_ok()) {
        OpenedProject& project = started.value();
        project.token = token;
        project.keeps = !token.empty() && opened.value().writable();
        if (!token.empty()) {
            project.user = load_user(opened.value(), token);
        }
    }
    return started;
}

} // namespace madder
