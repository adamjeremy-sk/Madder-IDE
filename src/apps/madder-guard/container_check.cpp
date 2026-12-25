// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container's facts checked against each other with udisks.

#include "apps/madder-guard/container_check.h"

#include <algorithm>
#include <string>
#include <vector>

#include "apps/madder-guard/lock_steps.h"
#include "apps/madder-guard/login_sweep.h"
#include "project/container_name.h"

namespace madder {

namespace {

constexpr const char* kInsideReason = "its file is inside another open encrypted project";

Status refused(const std::string& reason) {
    return Status::err(Error{"Refused the guard's call ContainerOpened: " + reason});
}

Status asked(const UdisksError& error) {
    return refused("udisks could not be asked: " + error.reason);
}

} // namespace

Status check_container_with_udisks(const GuardContainer& c, const UdisksClient& udisks, uid_t uid,
                                   const vermilion::KernelView& kernel) {
    if (c.file.substr(c.file.rfind('/') + 1) != container_file_name(c.digits)) {
        return refused("its file is not named by its digits");
    }
    const UdisksResult<std::string> backing = udisks.backing_file(c.loop);
    if (!backing) {
        return asked(backing.error());
    }
    if (!is_container_backing(backing.value(), c)) {
        return refused("its loop does not hold its file");
    }
    const UdisksResult<std::optional<std::string>> cleartext = udisks.cleartext_of(c.loop);
    if (!cleartext) {
        return asked(cleartext.error());
    }
    if (cleartext.value() != c.cleartext || c.filesystem != c.cleartext) {
        return refused("its cleartext device or file system is not its loop's");
    }
    const UdisksResult<std::vector<std::string>> points = udisks.mount_points(c.filesystem);
    if (!points) {
        return asked(points.error());
    }
    if (std::find(points.value().begin(), points.value().end(), c.mount) == points.value().end()) {
        return refused("its file system is not mounted at its mount point");
    }
    const UdisksResult<std::string> uuid = udisks.id_uuid(c.cleartext);
    if (!uuid) {
        return asked(uuid.error());
    }
    if (uuid.value() != c.fs_uuid) {
        return refused("its fs_uuid is not its file system's");
    }
    // Its file on the drive of another open container: a project inside another (R1f-4 (c)).
    const UdisksResult<std::vector<GuardContainer>> open = find_unlocked_containers(udisks, uid);
    if (!open) {
        return asked(open.error());
    }
    for (const GuardContainer& other : open.value()) {
        const UdisksResult<dev_t> number = other.cleartext == c.cleartext
                                               ? UdisksResult<dev_t>(dev_t{0})
                                               : udisks.device_number(other.cleartext);
        if (!number && has_gone(udisks, other.cleartext)) {
            continue; // locked just now: nothing is inside it (R3-12)
        }
        if (!number) {
            return asked(number.error());
        }
        if (number.value() != 0 && static_cast<std::uint64_t>(number.value()) == c.device) {
            return refused(kInsideReason);
        }
    }
    if (vermilion::encrypted_place(c.file, kernel)) {
        return refused(kInsideReason);
    }
    return ok_status();
}

} // namespace madder
