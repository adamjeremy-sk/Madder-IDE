// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// An open container's password changed, or set anew with its recovery key, by cryptsetup on a copy
// of its header area, which becomes its header backup and then its header, checked before and
// after every command.

#pragma once

#include <string.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "core/hash_key.h"
#include "project/container_open.h"
#include "project/container_session.h"
#include "project/luks_commands.h"
#include "project/luks_header.h"
#include "project/luks_tool.h"
#include "project/result.h"

namespace madder {

// The stages of a change of the keys (change_password()), as the tests' cut points name them.
enum class KeyStage {
    PartWritten, // the header area copied into the backup's part file
    CommandDone, // cryptsetup's command run on the part file
    Renamed,     // the part file renamed over the backup, the container not yet written
    AreaWriting, // the area being written into the container: `written` bytes of it are in
};

// Told each stage a change of the keys reaches (`written` is 0 but in AreaWriting, where it is
// told after each MiB); true stops the change there as a crash would, with nothing undone or
// synced, and the change fails with kStoppedAtCutReason. Only the tests give one.
using KeyCut = std::function<bool(KeyStage stage, std::uint64_t written)>;

// What making a container and changing its keys need beyond an open's rules: the cost of its key
// slots (the floor must match it), cryptsetup, and where the random bytes of its UUID and recovery
// key come from. The defaults are Madder's own; the tests give a cheap cost and floor, their own
// cryptsetup or none, bytes they know, and cut points.
struct KeyRules : OpenRules {
    ContainerCost cost = kContainerCost;
    std::function<Result<LuksTool>()> find_tool = [] { return LuksTool::find(); };
    vermilion::KeySources sources = vermilion::system_key_sources();
    KeyCut cut; // empty: no cut point
};

// The REASON a change adds, after the system's, when the container's header could not be written
// once its backup held the change: the next open writes the backup in (settle_header()).
inline constexpr const char* kFinishedAtOpenReason =
    "the copy of its header beside it holds the change, and the next open finishes it";

// How a change to an open container ended.
struct ChangeOutcome {
    bool done = false;
    ContainerFailure failure = ContainerFailure::Refused; // when not done
    // When not done: "Could not VERB PATH: REASON" (PATH where the file really is), or
    // kPasswordRuleMessage or kNotRecoveryKeyMessage alone. Never a secret.
    std::string message;
    explicit operator bool() const { return done; }
};

// The text of a secret, wiped when it goes.
struct WipedText {
    std::string text;
    ~WipedText() { explicit_bzero(text.data(), text.size()); }
};

// The kLuksHeaderBytes of the open container `fd`, read and checked (check_luks_header() with
// `floor` and `expect`), its UUID `uuid`. The error's message is a REASON: the check's, or
// luks_not_ours_reason() for another UUID.
Result<std::string> read_checked_header(int fd, const LuksFloor& floor, LuksSlots expect,
                                        const std::string& uuid);

// Changes the password of the open container `session` from `old_password` to `new_password`,
// which must be is_password_allowed() (else kPasswordRuleMessage), unless only the recovery key
// opens it (needs_new_password: kResetCutShortReason, reset_password() sets one), in this order:
// 1. the header read through the session's descriptor: the bytes the session keeps
//    (kHeaderChangedReason), holding both key slots (rules.floor);
// 2. cryptsetup found (rules.find_tool: kNoCryptsetupReason);
// 3. luksChangeKey of the password slot at rules.cost, on a copy (finding K2-1: cryptsetup writes
//    a header in several steps, and a crash between them leaves one the open refuses):
//    a. the container's header area (kHeaderAreaBytes) read through the descriptor, its start
//       the header the session keeps (kHeaderChangedReason), written to the header backup's part
//       file (HeaderBackupPart; kBackupNotWrittenReason with the system's reason, so a container
//       whose folder Madder cannot write keeps its keys);
//    b. the command run on the part file's descriptor: WrongKey when `old_password` does not
//       open that slot;
//    c. the part's header read and checked (both slots, rules.floor, the session's UUID);
//    d. the part synced and renamed over the backup (kBackupNotWrittenReason). Up to here any
//       failure removes the part and leaves the container as it was: the old password opens it;
//    e. the area written into the container (write_header_area()), and its header kept by the
//       session (header_backup Written), so that every later check compares with the bytes
//       cryptsetup wrote. A failure here adds kFinishedAtOpenReason: like a crash from d on, it
//       is finished by the next open, which writes the newer backup in.
//    rules.cut may stop it after a, b and d, and inside e (KeyStage).
// Messages read "Could not change the password of PATH: REASON".
ChangeOutcome change_password(ContainerSession& session, std::string_view old_password,
                              std::string_view new_password, const KeyRules& rules);

// Sets `new_password` as the password of the open container `session`, proved by the recovery key
// as the person typed it (`recovery_key`; read_recovery_key(), else WrongKey with
// kNotRecoveryKeyMessage), checked as change_password() checks: the header first; luksKillSlot of
// the password slot (WrongKey when the recovery key is wrong), on a copy as change_password()'s
// step 3 says, the copy holding the recovery key's slot alone, kept, and the session
// needs_new_password; then luksAddKey of the new password into the password slot, on a copy
// again, the copy holding both, kept. A container whose reset was cut short (needs_new_password)
// goes straight to luksAddKey. Messages read "Could not reset the password of PATH: REASON".
ChangeOutcome reset_password(ContainerSession& session, std::string_view recovery_key,
                             std::string_view new_password, const KeyRules& rules);

} // namespace madder
