// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// gvfs's files of one file system found by name in its folders, and deleted.

#include "apps/vermilion-guard/gvfs_metadata_clean.h"

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <memory>

#include "project/container_name.h"

namespace vermilion {
namespace {

// Deletes gvfs's files of `fs_uuid` in the folder `folder`, opened without following a link, and
// returns how many.
int clean_folder(const std::string& folder, const std::string& fs_uuid) {
    const int fd = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(fd >= 0 ? ::fdopendir(fd) : nullptr, &::closedir);
    if (!dir) {
        if (fd >= 0) {
            ::close(fd);
        }
        return 0;
    }
    int deleted = 0;
    while (const dirent* entry = ::readdir(dir.get())) {
        if (is_gvfs_metadata_file(entry->d_name, fs_uuid) &&
            ::unlinkat(fd, entry->d_name, 0) == 0) {
            ++deleted;
        }
    }
    return deleted;
}

} // namespace

bool is_gvfs_metadata_file(std::string_view name, std::string_view fs_uuid) {
    if (!is_container_uuid(fs_uuid)) {
        return false;
    }
    const std::string notes = "uuid-" + std::string(fs_uuid);
    if (name.substr(0, notes.size()) != notes) {
        return false;
    }
    return name.size() == notes.size() || name[notes.size()] == '-' || name[notes.size()] == '.';
}

int clean_gvfs_metadata(const std::string& data_dir, const std::string& runtime_dir,
                        const std::string& fs_uuid) {
    int deleted = clean_folder(data_dir + "/" + kGvfsMetadataFolder, fs_uuid);
    if (!runtime_dir.empty()) {
        deleted += clean_folder(runtime_dir + "/" + kGvfsMetadataFolder, fs_uuid);
    }
    return deleted;
}

} // namespace vermilion
