// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The notes gvfs keeps of an encrypted project's files (file managers' views, emblems, a viewer's
// page), deleted at its lock: they are kept outside the container, named by its file system's
// UUID, and hold the names of the files they are about.

#pragma once

#include <string>
#include <string_view>

namespace vermilion {

// The user service of gvfs's metadata daemon (gvfsd-metadata), which the caller stops through the
// person's user manager before clean_gvfs_metadata() runs (StopUnit, mode "replace", only when it
// is active). The daemon keeps every file's notes in memory and writes them back under the same
// name at its next write, so files deleted while it runs come back. Stopped, it is started again
// by D-Bus at its next use, with nothing of the old notes.
inline constexpr const char* kGvfsMetadataUnit = "gvfs-metadata.service";

// The folder gvfs keeps its notes in, in the person's XDG_DATA_HOME, and in XDG_RUNTIME_DIR, where
// it writes its journals when the home folder is on NFS.
inline constexpr const char* kGvfsMetadataFolder = "gvfs-metadata";

// Whether `name` is a file gvfs keeps for the file system whose UUID is `fs_uuid`: its notes,
// "uuid-UUID", or that name followed by "-" or "." and anything (its journals,
// "uuid-UUID-" 8 hexadecimal digits ".log"; the copy gvfs writes before renaming it,
// "uuid-UUID.XXXXXX"; a damaged one gvfs moved aside, "uuid-UUID.backup.TIME"). Never, when
// `fs_uuid` is not 36 characters, 8-4-4-4-12 lower-case hexadecimal digits (is_container_uuid()),
// as an ext4 file system's UUID is written.
bool is_gvfs_metadata_file(std::string_view name, std::string_view fs_uuid);

// Deletes gvfs's files of the file system whose UUID is `fs_uuid` (is_gvfs_metadata_file()) in
// `data_dir`/kGvfsMetadataFolder and, unless `runtime_dir` is empty, in
// `runtime_dir`/kGvfsMetadataFolder, and returns how many it deleted. Each kGvfsMetadataFolder is
// opened without following a link: one that is a link is passed over. A file there that is a link
// is deleted, never followed; a folder is left. Before it: the drive unmounted, so that nothing
// writes new notes of it, and kGvfsMetadataUnit stopped by the caller, or the daemon writes the
// deleted notes back.
int clean_gvfs_metadata(const std::string& data_dir, const std::string& runtime_dir,
                        const std::string& fs_uuid);

} // namespace vermilion
