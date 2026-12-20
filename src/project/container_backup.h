// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The open's settling of a container's header area with its backup beside it: the damaged or
// older one written again from the other, and never an older header over a newer one.

#pragma once

#include "core/result.h"
#include "project/container_file.h"
#include "project/container_session.h"
#include "project/luks_header.h"

namespace vermilion {

// The REASON of "Could not open PATH: REASON" when the container's header and its backup both
// pass and are as new as each other, but their headers differ: one was written by neither
// Vermilion nor cryptsetup, and nothing tells which is the container's.
inline constexpr const char* kHeaderBackupDiffersReason =
    "its header differs from the copy kept in the hidden .header file beside it, and neither is "
    "newer; a backup of the file is the way back";

// The REASON when the container's header fails the check but a copy of it that is still readable
// is newer than the backup: a change made outside Vermilion that did not finish. The older backup
// is never written over it.
inline constexpr const char* kHeaderNewerThanBackupReason =
    "its header was changed after the copy kept in the hidden .header file beside it, and the "
    "change did not finish; a backup of the file is the way back";

// What settle_header() did.
struct HeaderSettled {
    HeaderBackup backup = HeaderBackup::Missing;
    bool restored = false; // the backup was written into the container
};

// Settles the header area A of the container `file` with its backup B (read_header_backup(), the
// real user's), the open's step 3, while the file's lease is held so no other program has it
// open. "Passes" is check_luks_header() with `floor`, holding both key slots or slot 1 alone.
// B counts only when it passes, its UUID's digits name `file` (container_file_name()), and every
// copy of A that is readable (sound_luks_copies(), or A whole when it passes) names B's UUID and
// volume key. Then:
// - A equal to B: nothing written (Kept);
// - A failing, while no readable copy of it is newer than B (else kHeaderNewerThanBackupReason,
//   nothing written: a change made by hand with cryptsetup and cut short), or B newer (a higher
//   LuksHeader::sequence; a change cut short after the backup was renamed): B written into the
//   container (write_header_area()), restored, Kept;
// - A passing and newer (a change made by hand with cryptsetup): a new backup from A (Written,
//   or Missing when it cannot be written), so an old password never comes back;
// - both as new and their headers equal, the rest of the area not: B written in (a write of the
//   area cut short, which comes only after B is complete), restored, Kept;
// - both as new, their headers different: kHeaderBackupDiffersReason, nothing written.
// Without a B that counts: when A passes, a new backup from A (Written, or Missing when it cannot
// be written, as in another user's folder); when it fails, nothing written (Missing), and the
// open's check refuses A as before. Errors: kHeaderBackupDiffersReason,
// kHeaderNewerThanBackupReason, and the system's reason
// (or kHeaderChangedReason) when A cannot be read or B cannot be written into it.
Result<HeaderSettled> settle_header(const ContainerFile& file, const LuksFloor& floor);

} // namespace vermilion
