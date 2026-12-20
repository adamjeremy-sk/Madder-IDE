// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A project's personal file user.vpf on the disk: loaded with its last good copy kept beside it,
// a damaged one set aside, and saved at a close. Before any personal file is written, .gitignore is
// written when nothing has its name.

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/result.h"
#include "project/project_folder.h"
#include "project/user_file.h"

namespace vermilion {

// What .vermilion/.gitignore holds: git leaves out everything in the folder but the shared files
// (project.vpf and the project's dictionary, LB-34), so a personal file added by a later Vermilion
// is never committed either.
inline constexpr const char* kIgnoreFileText =
    "/*\n!/.gitignore\n!/project.vpf\n!/dictionary.txt\n";

// What load_user() found.
enum class UserState {
    Fresh,     // there is no user.vpf: the project starts with no tabs and its folders closed
    Loaded,    // the person's own file
    Damaged,   // a file that cannot be read or fails its list
    Elsewhere, // a good file without the seal of the project's secret number: someone else's, or
               // changed outside Vermilion; never used
};

struct UserLoad {
    UserState state = UserState::Fresh;
    UserFile file;       // with Loaded
    std::string message; // with Damaged: "Could not read PATH: REASON"
    // With Damaged and Elsewhere: the last good copy to offer, when there is one that passes every
    // check user.vpf must pass, its seal included; and when it was made.
    std::optional<UserFile> last_good;
    std::int64_t last_good_us = 0; // microseconds since the Unix epoch
    // With Loaded: why the last good copy could not be made, or empty.
    std::string backup_problem;
};

// Loads user.vpf of the project whose secret number is `token` (never empty). A file that cannot be
// read is Damaged, whoever wrote it; one that can, and is not sealed with the number, is Elsewhere.
// A loaded file is copied, byte for byte, to .user.vpf.bak when that holds anything else and the
// folder is writable().
UserLoad load_user(const ProjectFolder& folder, const std::string& token);

// The person's answer about a file that is Damaged or Elsewhere.
enum class LastGoodAnswer {
    UseCopy,    // go on from the last good copy
    StartFresh, // no tabs, every folder closed
};

struct UserSettled {
    UserFile file;       // what the project goes on with, `token` in it
    std::string problem; // why the disk could not be brought up to date, or empty
};

// Carries the answer out at once, so that a crash does not ask again: user.vpf is written anew,
// from the last good copy or empty, and the old one, which may hold a change made by hand, is kept
// as user.vpf.bad, the two in one step (ProjectFolder::replace()), so that a write that fails
// leaves the old file, and with it the question, as they were. UseCopy without a copy is
// StartFresh. In a folder that is not writable() nothing is written, which is no problem. A `load`
// that is Fresh or Loaded changes nothing: its file comes back.
UserSettled settle_user(const ProjectFolder& folder, const UserLoad& load, LastGoodAnswer answer,
                        const std::string& token);

// Saves `file` at a close: user.vpf first, which is read back, and only then the last good copy, so
// that one good file exists at every moment. A folder that has taken either name (a repository can
// hold one) is moved aside first, as user.vpf.bad. The first error is returned ("Could not write
// PATH: REASON"; kNotKeptReason when user.vpf reads back as something else).
Status save_user(const ProjectFolder& folder, const UserFile& file);

// Writes .vermilion/.gitignore (kIgnoreFileText) unless something has that name already, even
// something that takes it at the last moment: a file the project's people changed stays theirs.
Status ensure_ignore_file(const ProjectFolder& folder);

// REASON when a file reads back as something else than was written.
inline constexpr const char* kNotKeptReason = "the file does not hold what was written";

} // namespace vermilion
