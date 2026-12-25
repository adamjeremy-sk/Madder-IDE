// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The recovery folder inside an encrypted project: each folder on the way opened from the one
// before with O_NOFOLLOW.

#include "project/encrypted_recovery.h"

#include <fcntl.h>
#include <glib.h>
#include <unistd.h>

#include <cerrno>
#include <string>

#include "core/recovery_store.h"
#include "core/translate.h"
#include "project/madder_program.h"
#include "project/project_folder.h"

namespace madder {
namespace {

// The folder `name` opened from `above` (AT_FDCWD for a path) without following a link, closed
// when it goes; `fd` is -1 and `error` the errno when it did not open.
struct Folder {
    Folder(int above, const char* name)
        : fd(::openat(above, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)), error(errno) {
    }
    ~Folder() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    const int fd;
    const int error;
};

} // namespace

Result<vermilion::RecoveryFolder> encrypted_recovery_folder(const std::string& mount_point) {
    using Made = Result<vermilion::RecoveryFolder>;
    const char* program = kIdeGroup;
    const std::string path =
        mount_point + "/" + kProjectFolderName + "/recovery/" + std::string(program);
    const Folder mount(AT_FDCWD, mount_point.c_str());
    const Folder madder(mount.fd, kProjectFolderName);
    if (madder.fd < 0) {
        const int error = mount.fd < 0 ? mount.error : madder.error;
        const std::string reason = error == ELOOP || error == ENOTDIR
                                       ? std::string(vermilion::tr(vermilion::kRecoveryLinkMessage))
                                       : std::string("open folder: ") + g_strerror(error);
        return Made::err(Error{"Could not open " + path + ": " + reason});
    }
    // "recovery" as recovery_root() names it, then the program's folder.
    Made made = vermilion::RecoveryFolder::make_in(madder.fd, {"recovery", program});
    if (!made) {
        return Made::err(Error{"Could not open " + path + ": " + made.error().message});
    }
    return made;
}

} // namespace madder
