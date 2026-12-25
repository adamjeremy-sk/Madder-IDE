// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container the IDE says it opened, checked with udisks before the guard trusts what it says.

#pragma once

#include <sys/types.h>

#include "core/encrypted_place.h"
#include "project/guard_protocol.h"
#include "project/result.h"
#include "project/udisks_client.h"

namespace madder {

// Checks `container`, which check_guard_container() has passed, against udisks and the file
// system (blocking: run it off the main loop): its file's name is the one its digits give; its
// loop's file is that file, by the registered device and inode (is_container_backing()); its
// cleartext device is the one udisks shows unlocked over that loop; its file system is that
// cleartext device, mounted at its mount point; its file system's UUID is udisks' IdUUID of it;
// and its file is not on the drive of another of the person's (`uid`) unlocked containers
// (find_unlocked_containers(), registered or not: their cleartext devices' numbers), since a
// project is never kept inside another (R1f-4 (c), refused by Adam's decision of 2026-12-21;
// the IDE then locks it), nor in any other way inside an open project, such as on a disk image kept
// in one (encrypted_place() of it with `kernel`, which follows links, S3c-5, R4-9; also when that
// cannot be told). An error reads "Refused the guard's call ContainerOpened: REASON", REASON naming
// the field that does not fit or udisks' failure, never quoting a path.
Status check_container_with_udisks(const GuardContainer& container, const UdisksClient& udisks,
                                   uid_t uid, const vermilion::KernelView& kernel = {});

} // namespace madder
