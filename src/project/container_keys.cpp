// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The password changed and reset: each cryptsetup command on a copy of the header area, checked
// before it becomes the backup and then the header.

#include "project/container_keys.h"

#include <glib.h>

#include <utility>

#include "project/container_checks.h"
#include "project/header_backup.h"
#include "project/recovery_key.h"

namespace vermilion {

namespace {

constexpr const char* kChange = "change the password of";
constexpr const char* kReset = "reset the password of";

ChangeOutcome failed(const char* verb, const ContainerSession& session, ContainerFailure failure,
                     const std::string& reason) {
    return {false, failure,
            std::string("Could not ") + verb + " " + session.path() + ": " + reason};
}

// Before a command: cryptsetup, found once the header read through the session's descriptor is
// the one it keeps and holds `expect`. The error's message is a REASON.
Result<LuksTool> ready(const ContainerSession& session, const KeyRules& rules, LuksSlots expect) {
    const Result<std::string> now = read_header_bytes(session.fd());
    if (!now) {
        return Result<LuksTool>::err(now.error());
    }
    if (now.value() != session.facts().header) {
        return Result<LuksTool>::err({kHeaderChangedReason});
    }
    const Result<LuksHeader> checked = check_luks_header(now.value(), rules.floor, expect);
    if (!checked) {
        return Result<LuksTool>::err(checked.error());
    }
    return rules.find_tool();
}

// One cryptsetup command, run on the descriptor it is given: the part file's.
using KeyCommand = std::function<LuksRun(int fd)>;

// `command` on a copy of the session's header area, the copy checked holding `expect`, then made
// its backup and its header (change_password()'s step 3). A cut point leaves what a crash would.
ChangeOutcome on_copy(const char* verb, ContainerSession& session, const KeyRules& rules,
                      LuksSlots expect, const KeyCommand& command) {
    const auto refused = [verb, &session](const std::string& reason) {
        return failed(verb, session, ContainerFailure::Refused, reason);
    };
    const auto cut_at = [&rules](KeyStage stage) { return rules.cut && rules.cut(stage, 0); };
    const ContainerFile& file = *session.file();
    const Result<std::string> area = read_header_area(file.fd());
    if (!area) {
        return refused(area.error().message);
    }
    if (area.value().compare(0, kLuksHeaderBytes, session.facts().header) != 0) {
        return refused(kHeaderChangedReason);
    }
    g_autofree char* name = g_path_get_basename(file.path().c_str());
    Result<HeaderBackupPart> part = HeaderBackupPart::make(file.folder(), name, area.value());
    if (!part) {
        return refused(std::string(kBackupNotWrittenReason) + ": " + part.error().message);
    }
    if (cut_at(KeyStage::PartWritten)) {
        part.value().leave();
        return refused(kStoppedAtCutReason);
    }
    const LuksRun run = command(part.value().fd());
    if (run.outcome != LuksOutcome::Done) {
        return failed(verb, session,
                      run.outcome == LuksOutcome::WrongKey ? ContainerFailure::WrongKey
                                                           : ContainerFailure::Refused,
                      run.reason);
    }
    if (cut_at(KeyStage::CommandDone)) {
        part.value().leave();
        return refused(kStoppedAtCutReason);
    }
    const Result<std::string> header =
        read_checked_header(part.value().fd(), rules.floor, expect, session.facts().uuid);
    const Result<std::string> copy =
        header ? read_header_area(part.value().fd()) : Result<std::string>::err(header.error());
    if (!copy) {
        return refused(copy.error().message);
    }
    const Status renamed = part.value().commit();
    if (!renamed) {
        return refused(std::string(kBackupNotWrittenReason) + ": " + renamed.error().message);
    }
    if (cut_at(KeyStage::Renamed)) {
        return refused(kStoppedAtCutReason);
    }
    // From here on the backup holds the change: whatever stops the write, the next open ends it.
    AreaCut torn;
    if (rules.cut) {
        torn = [&rules](std::uint64_t written) {
            return rules.cut(KeyStage::AreaWriting, written);
        };
    }
    const Status written = write_header_area(file.fd(), copy.value(), torn);
    if (!written) {
        return refused(written.error().message + "; " + kFinishedAtOpenReason);
    }
    session.facts().header = header.value();
    session.facts().header_backup = HeaderBackup::Written;
    return {true, ContainerFailure::Refused, ""};
}

} // namespace

Result<std::string> read_checked_header(int fd, const LuksFloor& floor, LuksSlots expect,
                                        const std::string& uuid) {
    Result<std::string> bytes = read_header_bytes(fd);
    if (!bytes) {
        return bytes;
    }
    const Result<LuksHeader> checked = check_luks_header(bytes.value(), floor, expect);
    if (!checked) {
        return Result<std::string>::err(checked.error());
    }
    if (checked.value().uuid != uuid) {
        return Result<std::string>::err({luks_not_ours_reason("a UUID Vermilion does not make")});
    }
    return bytes;
}

ChangeOutcome change_password(ContainerSession& session, std::string_view old_password,
                              std::string_view new_password, const KeyRules& rules) {
    if (!is_password_allowed(new_password)) {
        return {false, ContainerFailure::Refused, kPasswordRuleMessage};
    }
    if (session.facts().needs_new_password) {
        return failed(kChange, session, ContainerFailure::Refused, kResetCutShortReason);
    }
    const Result<LuksTool> tool = ready(session, rules, LuksSlots::Both);
    if (!tool) {
        return failed(kChange, session, ContainerFailure::Refused, tool.error().message);
    }
    return on_copy(kChange, session, rules, LuksSlots::Both, [&](int fd) {
        return tool.value().change_password(fd, old_password, new_password, rules.cost);
    });
}

ChangeOutcome reset_password(ContainerSession& session, std::string_view recovery_key,
                             std::string_view new_password, const KeyRules& rules) {
    WipedText key;
    Result<std::string> read = read_recovery_key(recovery_key);
    if (!read) {
        return {false, ContainerFailure::WrongKey, kNotRecoveryKeyMessage};
    }
    key.text = std::move(read).value();
    if (!is_password_allowed(new_password)) {
        return {false, ContainerFailure::Refused, kPasswordRuleMessage};
    }
    const bool cut_short = session.facts().needs_new_password;
    const Result<LuksTool> tool =
        ready(session, rules, cut_short ? LuksSlots::RecoveryOnly : LuksSlots::Both);
    if (!tool) {
        return failed(kReset, session, ContainerFailure::Refused, tool.error().message);
    }
    if (!cut_short) {
        const ChangeOutcome killed =
            on_copy(kReset, session, rules, LuksSlots::RecoveryOnly,
                    [&](int fd) { return tool.value().kill_password(fd, key.text); });
        if (!killed) {
            return killed;
        }
        session.facts().needs_new_password = true;
    }
    ChangeOutcome added = on_copy(kReset, session, rules, LuksSlots::Both, [&](int fd) {
        return tool.value().add_key(fd, kPasswordSlot, key.text, new_password, rules.cost);
    });
    if (added) {
        session.facts().needs_new_password = false;
    }
    return added;
}

} // namespace vermilion
