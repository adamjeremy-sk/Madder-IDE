// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Making a project of a folder, checking one, and opening one: whose it is, whether it was moved,
// and what it starts with.

#pragma once

#include <string>

#include "core/hash_key.h"
#include "core/result.h"
#include "project/project_file.h"
#include "project/project_list.h"
#include "project/user_store.h"

namespace vermilion {

// Makes a project named `name` of the folder `folder`, which must exist: its .vermilion folder, the
// .gitignore in it and project.vpf, the last written last, so that a folder is a project only once
// everything is there. An error, and no project: a name that is not is_project_name() ("not a
// project name"), a folder that holds a project.vpf already ("Could not write PATH: File exists"),
// one that cannot be written ("Could not write PATH: REASON"), or one whose .vermilion is a link or
// a file (ProjectFolder::create()'s error). An empty .vermilion folder or its .gitignore may stay
// behind.
Status create_project(const std::string& folder, const std::string& name);

// Reads project.vpf of the project in `folder` and nothing else: what a switch checks before the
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
// 1. the one the list has for this folder, when its user.vpf or its last good copy is sealed with
//    it: what another checkout's file says comes after that;
// 2. the one its user.vpf is sealed with, or else its last good copy, when the list has that number
//    for a folder whose project is gone (project_is_gone()) or that now leads here by a link: the
//    project was moved or renamed, and its entry moves with it;
// 3. the one the list has for this folder;
// 4. a new one (make_project_token() with `sources`). A copy of a project that is still in its old
//    place, and a project the list has dropped, get one too: their user.vpf is Elsewhere, and they
//    start fresh.
// Nothing is written but the last good copy, with .gitignore when it is gone (load_user()). An
// error, with `list` unchanged, is check_project()'s.
Result<OpenedProject> open_project(const std::string& folder, ProjectList& list,
                                   const KeySources& sources);

} // namespace vermilion
