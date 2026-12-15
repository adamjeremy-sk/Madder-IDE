// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Files written into an open folder: through a temporary file that is renamed onto its name, so a
// link there is replaced and a failed write changes nothing.

#pragma once

#include <string>

#include "core/result.h"

namespace vermilion {

// How write_folder_file() makes a file.
enum class FolderWrite {
    Shared,   // committed with the project: permissions 0666 less the umask
    Personal, // one person's own: permissions 0600
    NewOnly,  // as Shared, but an error ("File exists") when the name is taken
};

// Writes `bytes` as the whole file `name` of the folder open as `folder`; `path` is its path, for
// the message. A temporary file beside it (".NAME." and 8 letters and digits) is flushed to the
// disk and renamed onto the name, which replaces a link there instead of writing through it, and
// the folder is flushed after the rename. A failed write leaves what `name` held and no temporary
// file. An error reads "Could not write PATH: REASON".
Status write_folder_file(int folder, const std::string& name, const std::string& path,
                         const std::string& bytes, FolderWrite how);

// Writes `bytes` as write_folder_file() does with Personal, and keeps what `name` held, whatever it
// is (a file, a link, a folder), by renaming it as move_aside() does. The old one leaves the name
// and the new one takes it in one step, so a crash or a full disk never leaves the name empty, and
// a failure leaves the old one where it was; a file system that cannot do that (RENAME_EXCHANGE)
// sees the old one leave first. With nothing at `name` it is write_folder_file(). An error reads as
// that function's or move_aside()'s.
Status replace_folder_file(int folder, const std::string& name, const std::string& path,
                           const std::string& bytes, const std::string& aside);

// Renames `name` of the folder open as `folder` to `to`, replacing what `to` held; a link is
// renamed, never followed. Where a folder is in the way (a file cannot replace a folder, nor a
// folder a file or a full folder), the first free name of `to`.1 to `to`.99 is taken instead.
// `path` is the path of `name`: an error reads "Could not rename PATH: REASON".
Status move_aside(int folder, const std::string& name, const std::string& path,
                  const std::string& to);

// "Could not write PATH: REASON".
Error folder_write_error(const std::string& path, const std::string& reason);

} // namespace vermilion
