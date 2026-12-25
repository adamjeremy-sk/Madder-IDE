// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Where a file is in a project: judged by where it really leads, links resolved, both when the tabs
// and folders are remembered and when they are brought back.

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/last_tabs.h"
#include "project/user_file.h"

namespace madder {

// In every function `project` is the project's folder where it really is
// (ProjectFolder::project()), and a place is a path relative to it.

// The place of the file or folder at `path` (absolute), or nothing when it is really outside the
// project, is the project's folder itself, or cannot be found. The name it was reached by is kept
// when that name lies in the project's folder and leads to the same file ("link.cpp" stays
// "link.cpp"); else its place is where it really is. A file that is gone from a folder that is
// still there counts by its name in that folder.
std::optional<std::string> place_in_project(const std::string& project, const std::string& path);

// What a place leads to.
enum class PlaceKind {
    Inside,  // something really in the project
    Outside, // a link, somewhere along the place, leads out of the project, or to something whose
             // real path cannot be found although it is there: it is never taken for Inside
    Missing, // nothing is there
};

PlaceKind look_at_place(const std::string& project, const std::string& place);

// What user.xml keeps at a close: `tabs` and the open `folders` (absolute paths) that are in the
// project, by their places and in their order, with the project's `token`. Tabs of files outside
// the project are not kept; the active tab is none when it was one of them.
UserFile remember_places(const std::string& project, const vermilion::LastTabs& tabs,
                         const std::vector<std::string>& folders, const std::string& token);

// The tabs of `file` as absolute paths, for plan_reopen() (core/reopen_plan.h): those that lead
// outside the project are left out, and those that are missing stay, so that they are named. With
// no active tab left, the first one is active.
vermilion::LastTabs remembered_tabs(const std::string& project, const UserFile& file);

// The folders of `file` that are folders in the project, as absolute paths.
std::vector<std::string> remembered_folders(const std::string& project, const UserFile& file);

} // namespace madder
