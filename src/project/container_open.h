// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Opening an encrypted project's container, its checks in the one order that keeps a tampered or
// received container from showing anything but what its owner encrypted.

#pragma once

#include <sys/types.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/encrypted_place.h"
#include "core/result.h"
#include "project/container_checks.h"
#include "project/container_file.h"
#include "project/container_session.h"
#include "project/luks_header.h"
#include "project/udisks_client.h"

namespace vermilion {

// REASONs of "Could not open PATH: REASON".
inline constexpr const char* kAlreadyUnlockedReason = "it is already unlocked outside Vermilion";
inline constexpr const char* kResetCutShortReason =
    "a change of its password with the recovery key was cut short; open it with the recovery key, "
    "then set a new password";

// Which secret the person gave.
enum class ContainerKey {
    Password,
    RecoveryKey, // as typed: read_recovery_key() makes it plain
};

// What an open needs beyond the container. The defaults are Vermilion's own; the tests give a
// cheap floor, their own places and mount table, a file system answer, a smaller least size, and
// their own view of the kernel.
struct OpenRules {
    LuksFloor floor = kLuksFloor;
    MountPlaces places;
    std::function<Result<std::string>()> mount_table = read_mount_table;
    FileSystemCall file_system = file_system_of;
    std::uint64_t least_bytes = kContainerLeastBytes; // the smallest container made or opened
    uid_t owner = ::getuid(); // the user whose project root opens read-write: the real user
    KernelView kernel;        // where encrypted_place() looks
};

// Why a step stopped: its kind and its REASON.
struct ContainerError {
    ContainerFailure failure = ContainerFailure::Refused;
    std::string reason;
};

// An open container, or why there is none.
struct OpenOutcome {
    std::optional<ContainerSession> session;
    ContainerFailure failure = ContainerFailure::Refused;
    // "Could not open PATH: REASON", PATH as given; with "; it could not be locked again: REASON"
    // when undoing the attach failed too. Never a secret.
    std::string message;
    explicit operator bool() const { return session.has_value(); }
};

// Opens the container file `path` with `secret` through udisks (`client`; the session keeps a
// reference of its own to its connection), in this order; any failure from step 5 on unmounts,
// locks and detaches at once:
// 1. core dumps off for this process (never set back), before a byte of it is read; refused
//    while G_DBUS_DEBUG would print the messages, the secret among them (kDbusDebugReason), and
//    when the file's folder lies inside an open encrypted project (encrypted_place() with
//    rules.kernel: kInsideEncryptedReason, project_open.h): a project is never kept inside another
//    (R1f-4 (c)), but what another tool encrypted, such as a home kept by systemd-homed, is an
//    ordinary place (R3-15; both by Adam's decision of 2026-12-21);
// 2. the file opened once (ContainerFile::open, rules.file_system): from here on only this
//    descriptor is used; its write lease taken (FileLease): kOtherProgramReason while another
//    program has it open (AlreadyUnlocked when that is a loop device of it), and at every check
//    after this one, once another program opened it;
// 3. its header area settled with its header backup beside it (settle_header(), while the lease is
//    held: a backup of its own written in where the container's header is damaged or older,
//    header_restored; a new backup written from a header that passes where there was none or an
//    older one; header_backup says which; kHeaderBackupDiffersReason), then its first 32 KiB read
//    and checked (check_luks_header, rules.floor) as holding both key slots;
//    with the recovery key, slot 1 alone also opens (needs_new_password); with the password, that
//    is kResetCutShortReason;
// 4. no loop device already has this file: else AlreadyUnlocked (lock_outside() locks it);
// 5. LoopSetup of the descriptor; 6. Unlock with the secret (WrongKey), then SetAutoclear; when
//    either times out (kUdisksTimedOutReason), the lock waits for udisks to finish it, however
//    long that takes, and locks what it finds of the file (ContainerSession::unlock()), before
//    the open returns;
// 7 to 13: mount_container().
// `cancel` (may be null) is looked at before each udisks step: Cancelled. The lease is released
// before the session is returned. udisks' failures keep their kind (NotAuthorized, NoUdisks).
OpenOutcome open_container(const UdisksClient& client, const std::string& path, ContainerKey key,
                           std::string_view secret, const OpenRules& rules = {},
                           const std::atomic<bool>* cancel = nullptr);

// The open's steps after Unlock, for a container just unlocked (or formatted, at the making), its
// facts' digits and header already set and its lease held:
// 7. the lease is still whole; the header read again through the descriptor is the 32 KiB
//    checked, and the superblock's place in the file does not looks_like_plain_ext4 (a write
//    still there, a null cipher; a write put back before this read is the lease's to stop);
// 8. the cleartext device holds ext4 (udisks' IdType);
// 9. its label set to the digits, then 10. mounted;
// 11. check_mount(): exactly MEDIA/USER/DIGITS, that device, read-write, nosuid, nodev; a folder
//     left in that place gives the command that removes it;
// 12. step 7 again, after ext4 wrote its superblock at the mount;
// 13. read_only when the root folder's owner is not rules.owner (another user's).
// Nothing when every step passed; else why not (the caller locks the session).
std::optional<ContainerError> mount_container(ContainerSession& session, const OpenRules& rules,
                                              const std::atomic<bool>* cancel);

} // namespace vermilion
