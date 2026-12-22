// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// An encrypted project made: its container file made and filled, its two keys set by cryptsetup,
// ext4 made inside through udisks and opened as the open does, and the project made in it; and a
// container grown while it is open.

#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include "project/container_file.h"
#include "project/container_keys.h"
#include "project/container_open.h"
#include "project/container_session.h"
#include "project/udisks_client.h"

namespace vermilion {

// How many new UUIDs a make tries while each one's file name is taken.
inline constexpr int kMakeTries = 5;

// The REASON of "Could not grow PATH: REASON" for a container that was locked.
inline constexpr const char* kNotOpenReason = "it is not open";

// A container made and open, with its recovery key, or why there is none.
struct MakeOutcome : OpenOutcome {
    // The recovery key as it is shown (show_recovery_key()), to be shown once: the caller wipes it.
    std::string recovery_key;
};

// Makes an encrypted project named `name` in a new container file of `size` bytes in the folder
// `folder`, with `password`, and opens it, in this order:
// 1. core dumps off for this process (never set back);
// 2. refused before anything is made: G_DBUS_DEBUG set to print messages (kDbusDebugReason), a
//    folder inside an open encrypted project (encrypted_place() with rules.kernel:
//    kInsideEncryptedReason; a project is never kept inside another, R1f-4 (c), but a home or an
//    image encrypted by another tool is an ordinary place, R3-15), a password that
//    is not is_password_allowed() (kPasswordRuleMessage alone), a name that is not
//    is_project_name() ("not a project name"), no cryptsetup (rules.find_tool), no random bytes
//    for the recovery key (rules.sources);
// 3. a new UUID (make_container_uuid(rules.sources)) names the file, made and filled by
//    ContainerFile::make() (its refusals, `progress` and `cancel`, rules.file_system); while the
//    name is taken, a new UUID, kMakeTries times at most;
// 4. luksFormat with the password at rules.cost on the file's descriptor; the header checked
//    (the password's slot alone, rules.floor, the UUID given); luksAddKey of the recovery key; the
//    write lease taken, only now, since cryptsetup opens the file anew and would wait for a lease;
//    the header checked holding both slots, and kept; the file given its name; its header area
//    written as its header backup beside it (header_backup.h; kBackupNotWrittenReason with the
//    system's reason when it cannot be);
// 5. LoopSetup, Unlock with the password, then ext4 made on it (Format: owned by this user,
//    labelled with the digits, its UUID container_fs_uuid() of the container's);
// 6. mount_container(), the open's steps 7 to 13;
// 7. create_encrypted_project() in the mount point with `name`, which goes nowhere else.
// `cancel` (may be null) is also looked at between the steps. Any failure once the file is made
// locks and detaches what was attached, then removes the file if its name still leads to it, and
// its header backup; when the lock fails, both stay and the message adds "; it could not be locked
// again: REASON". Messages read "Could not make PATH: REASON", PATH the folder until the file has
// its name; never a secret or the project's name.
MakeOutcome make_container(const UdisksClient& client, const std::string& folder,
                           std::uint64_t size, const std::string& name, std::string_view password,
                           const KeyRules& rules = {}, const ContainerProgress& progress = {},
                           const std::atomic<bool>* cancel = nullptr);

// Grows the open container `session` to `size` bytes while it stays open, in this order:
// 1. its file grown, the new bytes filled (ContainerFile::grow(): its refusals, `progress` and
//    `cancel`, rules.file_system; Cancel or a failed write cuts the file back). A size equal to the
//    file's skips this step: that finishes a grow that stopped after it;
// 2. the header and the data's start as the session keeps them (check_unchanged()), since udisks'
//    cryptsetup reads the header next;
// 3. Encrypted.Resize to all the file holds, proved by `password` (WrongKey); udisks makes the
//    loop device take the file's new size first;
// 4. step 2 again; 5. Filesystem.Resize to all the device holds, while it stays mounted.
// From step 2 on nothing cuts the file back, since the devices may already map its new bytes.
// Nothing in the header area changes, so the header backup is not written again (why: at steps 2
// to 5 in container_make.cpp).
// Messages read "Could not grow PATH: REASON"; kNotOpenReason once the session was locked, and
// kDbusDebugReason, before anything, while G_DBUS_DEBUG would print the password.
ChangeOutcome grow_container(ContainerSession& session, std::uint64_t size,
                             std::string_view password, const OpenRules& rules = {},
                             const ContainerProgress& progress = {},
                             const std::atomic<bool>* cancel = nullptr);

// Whether to offer to grow a project whose file system has `free_bytes` free of `size_bytes`:
// when less than a tenth is free.
bool should_offer_to_grow(std::uint64_t free_bytes, std::uint64_t size_bytes);

} // namespace vermilion
