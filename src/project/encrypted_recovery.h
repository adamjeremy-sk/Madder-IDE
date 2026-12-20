// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE's recovery copies of an encrypted project, kept inside its container: their folder,
// reached from the mount point without following a link at any level.

#pragma once

#include <string>

#include "core/recovery_folder.h"
#include "core/result.h"

namespace vermilion {

// The IDE's recovery folder of the encrypted project mounted at `mount_point`,
// MOUNT/.vermilion/recovery/ide, open, so that the copies of its unsaved text never leave the
// container. The mount point and its .vermilion folder are opened, never made; "recovery" and
// "ide" are made with mode 0700 when nothing has their names (RecoveryFolder::make_in). The
// container may have been made by someone else, so none of the four may be a link: a link at any
// level is refused, and nothing is made where it leads (the folders above the mount point are the
// system's and are followed). The project's .gitignore leaves the folder out of git. The open
// folder keeps the drive busy: let it go before the container is locked. An error reads "Could not
// open MOUNT/.vermilion/recovery/ide: REASON", REASON kRecoveryLinkMessage for a link or a file on
// the way, else what failed and the system's reason.
Result<RecoveryFolder> encrypted_recovery_folder(const std::string& mount_point);

} // namespace vermilion
