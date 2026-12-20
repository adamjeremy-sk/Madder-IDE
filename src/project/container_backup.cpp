// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The header area and its backup compared at the open, in the order container_backup.h gives.

#include "project/container_backup.h"

#include <glib.h>
#include <unistd.h>

#include <optional>
#include <string>

#include "project/container_name.h"
#include "project/header_backup.h"

namespace vermilion {

namespace {

// The check of the open: both key slots, or the recovery key's alone (a reset cut short).
Result<LuksHeader> check_either(std::string_view bytes, const LuksFloor& floor) {
    Result<LuksHeader> both = check_luks_header(bytes, floor, LuksSlots::Both);
    return both ? std::move(both) : check_luks_header(bytes, floor, LuksSlots::RecoveryOnly);
}

// Whether the backup `kept` checked is the container's own: it names the file `name`, and the
// container's header, `now` when it passes, else each copy of `area` still readable, names its
// UUID and volume key. A copy that names nothing readable leaves nothing to compare.
bool is_own_backup(const LuksHeader& kept, const std::string& name, std::string_view area,
                   const Result<LuksHeader>& now) {
    if (container_file_name(kept.digits) != name) {
        return false;
    }
    if (now) {
        return now.value().uuid == kept.uuid && now.value().key_digest == kept.key_digest;
    }
    for (const LuksCopyNames& copy : sound_luks_copies(area)) {
        if (copy.uuid != kept.uuid || copy.key_digest != kept.key_digest) {
            return false;
        }
    }
    return true;
}

Result<HeaderSettled> settled(HeaderBackup backup, bool restored = false) {
    return Result<HeaderSettled>::ok({backup, restored});
}

// A new backup of `file` from `area`; Missing when it cannot be written (never fatal).
Result<HeaderSettled> back_up(const ContainerFile& file, const std::string& name,
                              std::string_view area) {
    const Status written = write_header_backup(file.folder(), name, area);
    return settled(written ? HeaderBackup::Written : HeaderBackup::Missing);
}

// The backup `kept` written into `file`, whose header it then is.
Result<HeaderSettled> restore(const ContainerFile& file, std::string_view kept) {
    const Status written = write_header_area(file.fd(), kept);
    if (!written) {
        return Result<HeaderSettled>::err(written.error());
    }
    return settled(HeaderBackup::Kept, true);
}

} // namespace

Result<HeaderSettled> settle_header(const ContainerFile& file, const LuksFloor& floor) {
    const Result<std::string> area = read_header_area(file.fd());
    if (!area) {
        return Result<HeaderSettled>::err(area.error());
    }
    g_autofree char* base = g_path_get_basename(file.path().c_str());
    const std::string name = base;
    const Result<LuksHeader> now = check_either(area.value(), floor);
    const std::optional<std::string> backup = read_header_backup(file.folder(), name, ::getuid());
    const Result<LuksHeader> kept =
        backup ? check_either(*backup, floor) : Result<LuksHeader>::err({"no backup"});
    if (!kept || !is_own_backup(kept.value(), name, area.value(), now)) {
        return now ? back_up(file, name, area.value()) : settled(HeaderBackup::Missing);
    }
    if (*backup == area.value()) {
        return settled(HeaderBackup::Kept);
    }
    if (!now) {
        for (const LuksCopyNames& copy : sound_luks_copies(area.value())) {
            if (copy.sequence > kept.value().sequence) {
                return Result<HeaderSettled>::err({kHeaderNewerThanBackupReason});
            }
        }
        return restore(file, *backup);
    }
    if (kept.value().sequence > now.value().sequence) {
        return restore(file, *backup);
    }
    if (now.value().sequence > kept.value().sequence) {
        return back_up(file, name, area.value());
    }
    // As new as each other: the same header with other key slot bytes is only ever a write of
    // the area cut short, since the backup is complete before the area is written.
    if (backup->compare(0, kLuksHeaderBytes, area.value(), 0, kLuksHeaderBytes) == 0) {
        return restore(file, *backup);
    }
    return Result<HeaderSettled>::err({kHeaderBackupDiffersReason});
}

} // namespace vermilion
