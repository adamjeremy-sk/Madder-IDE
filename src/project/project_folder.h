// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A project's .vermilion/ folder, opened without following links: its files are read, written and
// set aside through it, so a link planted in a project leads nowhere.

#pragma once

#include <cstddef>
#include <string>

#include "core/result.h"
#include "project/folder_read.h"
#include "project/folder_write.h"

namespace vermilion {

// The folder inside a project's folder that holds Vermilion's files.
inline constexpr const char* kProjectFolderName = ".vermilion";

// The files in it, by name (a name never changes).
inline constexpr const char* kProjectFileName = "project.vpf";  // shared, committed
inline constexpr const char* kIgnoreFileName = ".gitignore";    // shared, committed
inline constexpr const char* kUserFileName = "user.vpf";        // one person's own
inline constexpr const char* kUserBackupName = ".user.vpf.bak"; // its last good copy
inline constexpr const char* kUserBadName = "user.vpf.bad";     // a damaged one set aside
// The project's dictionary, shared and committed (LB-34).
inline constexpr const char* kDictionaryName = "dictionary.txt";

// The open .vermilion/ folder of one project. Every path the project's own folder is reached by may
// hold links (it is the person's), but .vermilion itself and the files in it must be real: each is
// opened relative to the folder above it with O_NOFOLLOW and looked at again once it is open, so
// nothing can be swapped in between. Not copyable; the folder is closed when the object goes. Main
// thread or worker thread; one object, one thread.
class ProjectFolder {
public:
    ProjectFolder(ProjectFolder&& other) noexcept;
    ProjectFolder& operator=(ProjectFolder&& other) noexcept;
    ~ProjectFolder();

    ProjectFolder(const ProjectFolder&) = delete;
    ProjectFolder& operator=(const ProjectFolder&) = delete;

    // Opens the .vermilion folder of the project in the folder `project`, links in `project`
    // itself followed. An error, "Could not read PATH: REASON", names `project` when that folder
    // cannot be found or opened (the system's reason), else PROJECT/.vermilion: kLinkReason for a
    // link, kNotFolderReason for anything else that is not a folder, else the system's reason.
    static Result<ProjectFolder> open(const std::string& project);

    // As open(), after making the .vermilion folder (permissions 0777 less the umask) when nothing
    // has that name. When it cannot be made: "Could not write PROJECT/.vermilion: REASON".
    static Result<ProjectFolder> create(const std::string& project);

    // The project's folder where it really is: absolute, with every link resolved.
    const std::string& project() const { return project_; }

    // The path of `name` in the .vermilion folder, for messages.
    std::string path_of(const std::string& name) const;

    // read_folder_file() of `name` in the folder.
    FolderBytes read(const std::string& name, std::size_t max_bytes) const;

    // write_folder_file() of `name` in the folder.
    Status write(const std::string& name, const std::string& bytes, FolderWrite how) const;

    // replace_folder_file() of `name` in the folder: what it held is kept as `aside`.
    Status replace(const std::string& name, const std::string& bytes,
                   const std::string& aside) const;

    // move_aside() of `name` in the folder.
    Status set_aside(const std::string& name, const std::string& to) const;

    // Whether anything has the name `name`, a link that leads nowhere included.
    bool holds(const std::string& name) const;

    // Whether `name` is a folder, a link to one not counted.
    bool holds_folder(const std::string& name) const;

    // Whether this person can make and rename files in the .vermilion folder: false without the
    // permission and on a file system mounted read-only.
    bool writable() const;

    // REASON for a file where the .vermilion folder must be.
    static constexpr const char* kNotFolderReason = "Not a directory";

private:
    ProjectFolder(int fd, std::string project);

    int fd_ = -1; // the open .vermilion folder, or -1 once moved from
    std::string project_;
};

// Whether the project that was in the folder `project` is gone: nothing has the path of its
// project.vpf any more. False when anything is there, and when that cannot be found out (a folder
// this person cannot look into), since the project may be there still. A drive that is not mounted
// looks gone.
bool project_is_gone(const std::string& project);

} // namespace vermilion
