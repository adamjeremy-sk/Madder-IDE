// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Making a project of a folder, checking one, and opening one: whose it is, whether it was moved,
// and what it starts with.

#pragma once

#include <string>

#include "core/encrypted_place.h"
#include "core/hash_key.h"
#include "project/project_file.h"
#include "project/project_list.h"
#include "project/result.h"
#include "project/user_store.h"

namespace madder {

class ContainerSession;

// The REASON of the plain routes' refusal of a folder inside an open encrypted container (review
// 2, finding 5): such a project is made and opened only with its container, through the encrypted
// entries below, so that its name never reaches the list of projects (state.ini).
inline constexpr const char* kInsideEncryptedReason =
    "it is inside an open encrypted container; an encrypted project is opened from its .madder "
    "file";

// Makes a project named `name` of the folder `folder`, which must exist: its .madder folder, the
// .gitignore in it and project.xml, the last written last, so that a folder is a project only once
// everything is there. An error, and no project: a folder inside an open encrypted container
// (encrypted_place() with `kernel`): "Could not write PATH: " kInsideEncryptedReason; a name that
// is not is_project_name() ("not a project name"), a folder that holds a project.xml already
// ("Could not write PATH: File exists"), one that cannot be written ("Could not write PATH:
// REASON"), or one whose .madder is a link or a file (ProjectFolder::create()'s error). An
// empty .madder folder or its .gitignore may stay behind.
Status create_project(const std::string& folder, const std::string& name,
                      const vermilion::KernelView& kernel = {});

// The encrypted make's own way to create_project(): the project named `name` made in the mount
// point of `session`, the container that Madder mounted and checked (container_make.h). The
// same errors but the refusal.
Status create_encrypted_project(const ContainerSession& session, const std::string& name);

// Reads project.xml of the project in `folder` and nothing else: what a switch checks before the
// open project is closed. An error reads "Could not read PATH: REASON".
Result<ProjectFile> check_project(const std::string& folder);

// A project that has been opened.
struct OpenedProject {
    std::string path; // its folder where it really is: the one every place is relative to
    ProjectFile file;
    std::string token; // its secret number; empty when none could be made
    // Whether its tabs and folders can be kept at the close: false in a folder that cannot be
    // written and without a secret number. The person is told at once, and the close never tries.
    bool keeps = true;
    // Where the list had it, when it was moved or renamed since; empty otherwise.
    std::string moved_from;
    // Its tabs and folders. Damaged and Elsewhere wait for settle_user(); with no last good copy
    // there is nothing to ask, and the answer is StartFresh.
    UserLoad user;
};

// Opens the project in `folder` and puts it first in `list` (the caller stores the list). Its
// secret number is, in this order:
// 1. the one the list has for this folder, when its user.xml or its last good copy is sealed with
//    it: what another checkout's file says comes after that;
// 2. the one its user.xml is sealed with, or else its last good copy, when the list has that number
//    for a folder whose project is gone (project_is_gone()) or that now leads here by a link: the
//    project was moved or renamed, and its entry moves with it;
// 3. the one the list has for this folder;
// 4. a new one (make_project_token() with `sources`). A copy of a project that is still in its old
//    place, and a project the list has dropped, get one too: their user.xml is Elsewhere, and they
//    start fresh.
// Nothing is written but the last good copy, with .gitignore when it is gone (load_user()). An
// error, with `list` unchanged, is check_project()'s, or for a folder inside an open encrypted
// container (encrypted_place() with `kernel`) "Could not open PATH: " kInsideEncryptedReason.
Result<OpenedProject> open_project(const std::string& folder, ProjectList& list,
                                   const vermilion::KeySources& sources,
                                   const vermilion::KernelView& kernel = {});

// The encrypted open's own way to open_project() (for M3.3): the project in the mount point of
// `session`, with the secret number `token` that the list's encrypted entry holds, or a new one.
// The list is not touched, so the project's name goes nowhere outside the container; the caller
// keeps the encrypted entry. `keeps` is false without a token or in a folder that cannot be
// written. The errors are check_project()'s.
Result<OpenedProject> open_encrypted_project(const ContainerSession& session,
                                             const std::string& token);

} // namespace madder
