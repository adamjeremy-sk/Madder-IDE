// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// ProjectFolder: the .vermilion folder opened from the project's real folder, never through a link,
// and its files reached from it.

#include "project/project_folder.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include "project/xml_messages.h"

namespace vermilion {

namespace {

// "Could not read PATH: REASON".
Error read_error(const std::string& path, const std::string& reason) {
    return Error{"Could not read " + path + ": " + reason};
}

} // namespace

ProjectFolder::ProjectFolder(int fd, std::string project) : fd_(fd), project_(std::move(project)) {}

ProjectFolder::ProjectFolder(ProjectFolder&& other) noexcept
    : fd_(std::exchange(other.fd_, -1)), project_(std::move(other.project_)) {}

ProjectFolder& ProjectFolder::operator=(ProjectFolder&& other) noexcept {
    if (this != &other) {
        if (fd_ != -1) {
            ::close(fd_);
        }
        fd_ = std::exchange(other.fd_, -1);
        project_ = std::move(other.project_);
    }
    return *this;
}

ProjectFolder::~ProjectFolder() {
    if (fd_ != -1) {
        ::close(fd_);
    }
}

Result<ProjectFolder> ProjectFolder::open(const std::string& project) {
    std::unique_ptr<char, decltype(&std::free)> real(::realpath(project.c_str(), nullptr),
                                                     &std::free);
    if (real == nullptr) {
        return Result<ProjectFolder>::err(read_error(project, g_strerror(errno)));
    }
    const std::string target = std::string(real.get()) + "/" + kProjectFolderName;
    const int parent = ::open(real.get(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0) {
        return Result<ProjectFolder>::err(read_error(project, g_strerror(errno)));
    }
    const int fd =
        ::openat(parent, kProjectFolderName, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        const int open_errno = errno;
        struct stat st;
        if (::fstatat(parent, kProjectFolderName, &st, AT_SYMLINK_NOFOLLOW) == 0) {
            ::close(parent);
            if (S_ISLNK(st.st_mode)) {
                return Result<ProjectFolder>::err(read_error(target, kLinkReason));
            }
            if (!S_ISDIR(st.st_mode)) {
                return Result<ProjectFolder>::err(read_error(target, kNotFolderReason));
            }
            return Result<ProjectFolder>::err(read_error(target, g_strerror(open_errno)));
        }
        ::close(parent);
        return Result<ProjectFolder>::err(read_error(target, g_strerror(open_errno)));
    }
    ::close(parent);
    return Result<ProjectFolder>::ok(ProjectFolder(fd, std::string(real.get())));
}

Result<ProjectFolder> ProjectFolder::create(const std::string& project) {
    const std::string target = project + "/" + kProjectFolderName;
    if (::mkdir(target.c_str(), 0777) != 0 && errno != EEXIST) {
        return Result<ProjectFolder>::err(folder_write_error(target, g_strerror(errno)));
    }
    return open(project);
}

std::string ProjectFolder::path_of(const std::string& name) const {
    return project_ + "/" + kProjectFolderName + "/" + name;
}

FolderBytes ProjectFolder::read(const std::string& name, std::size_t max_bytes) const {
    return read_folder_file(fd_, name, path_of(name), max_bytes);
}

Status ProjectFolder::write(const std::string& name, const std::string& bytes,
                            FolderWrite how) const {
    return write_folder_file(fd_, name, path_of(name), bytes, how);
}

Status ProjectFolder::replace(const std::string& name, const std::string& bytes,
                              const std::string& aside) const {
    return replace_folder_file(fd_, name, path_of(name), bytes, aside);
}

Status ProjectFolder::set_aside(const std::string& name, const std::string& to) const {
    return move_aside(fd_, name, path_of(name), to);
}

bool ProjectFolder::holds(const std::string& name) const {
    struct stat st;
    return ::fstatat(fd_, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0;
}

bool ProjectFolder::holds_folder(const std::string& name) const {
    struct stat st;
    return ::fstatat(fd_, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(st.st_mode);
}

bool ProjectFolder::writable() const {
    return ::faccessat(fd_, ".", W_OK | X_OK, AT_EACCESS) == 0;
}

bool project_is_gone(const std::string& project) {
    const std::string path = project + "/" + kProjectFolderName + "/" + kProjectFileName;
    struct stat st;
    if (::lstat(path.c_str(), &st) != 0) {
        return errno == ENOENT || errno == ENOTDIR;
    }
    return false;
}

} // namespace vermilion
