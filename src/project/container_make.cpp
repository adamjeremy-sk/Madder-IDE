// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container made step by step, in the order container_make.h gives, undone and removed on any
// failure; and grown while open.

#include "project/container_make.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <optional>
#include <utility>

#include "project/container_checks.h"
#include "project/container_name.h"
#include "project/header_backup.h"
#include "project/project_file.h"
#include "project/project_open.h"
#include "project/recovery_key.h"

namespace madder {

namespace {

bool cancelled(const std::atomic<bool>* cancel) {
    return cancel != nullptr && cancel->load();
}

ContainerError udisks_error(const UdisksError& error) {
    return ContainerError{failure_of(error), error.reason};
}

MakeOutcome stopped(const std::string& where, ContainerFailure failure, const std::string& reason) {
    MakeOutcome outcome;
    outcome.failure = failure;
    outcome.message = "Could not make " + where + ": " + reason;
    return outcome;
}

// Removes the file `path` if its name still leads to the file `made`, and the header backup of
// the container named `name` beside it, which only this make can have written.
void remove_made(const std::string& path, const struct stat& made, const std::string& name) {
    g_autofree char* folder = g_path_get_dirname(path.c_str());
    g_autofree char* file = g_path_get_basename(path.c_str());
    const int dir = ::open(folder, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    struct stat named {};
    if (dir >= 0 && ::fstatat(dir, file, &named, AT_SYMLINK_NOFOLLOW) == 0 &&
        named.st_dev == made.st_dev && named.st_ino == made.st_ino) {
        ::unlinkat(dir, file, 0);
    }
    if (dir >= 0) {
        ::unlinkat(dir, header_backup_name(name).c_str(), 0);
        ::close(dir);
    }
}

// A failure once the file `made` exists: what was attached is locked, then the file removed, with
// its header backup.
MakeOutcome undone(ContainerSession& session, const std::string& path, const struct stat& made,
                   const ContainerError& error) {
    MakeOutcome outcome = stopped(path, error.failure, error.reason);
    const std::string real = session.path();
    const LockReport undo = lock_container(session);
    if (!undo.locked) {
        outcome.message += "; it could not be locked again: " + undo.reason;
        return outcome;
    }
    g_autofree char* name = g_path_get_basename(path.c_str());
    remove_made(real, made, name);
    return outcome;
}

// Writes the header backup of the session's container, named `name`, from its header area, which
// must start with the header the session keeps. Empty when written; else the REASON.
std::string back_up(ContainerSession& session, const std::string& name) {
    const Result<std::string> area = read_header_area(session.fd());
    if (!area) {
        return area.error().message;
    }
    if (area.value().compare(0, kLuksHeaderBytes, session.facts().header) != 0) {
        return kHeaderChangedReason;
    }
    const Status written = write_header_backup(session.file()->folder(), name, area.value());
    if (!written) {
        return std::string(kBackupNotWrittenReason) + ": " + written.error().message;
    }
    session.facts().header_backup = HeaderBackup::Written;
    return {};
}

ContainerError refused(const std::string& reason) {
    return ContainerError{ContainerFailure::Refused, reason};
}

// Steps 4 to 7 of make_container() on the session's file; nothing when all were done.
std::optional<ContainerError> make_inside(ContainerSession& session, const LuksTool& tool,
                                          const std::string& uuid, std::string_view password,
                                          const std::string& recovery, const std::string& name,
                                          const KeyRules& rules, const std::atomic<bool>* cancel) {
    const std::string digits = container_digits(uuid);
    const ContainerError stop{ContainerFailure::Cancelled, kContainerCancelledReason};
    if (cancelled(cancel)) {
        return stop;
    }
    LuksRun run = tool.format(session.fd(), uuid, password, rules.cost);
    if (run.outcome != LuksOutcome::Done) {
        return refused(run.reason);
    }
    Result<std::string> header =
        read_checked_header(session.fd(), rules.floor, LuksSlots::Password, uuid);
    if (!header) {
        return refused(header.error().message);
    }
    if (cancelled(cancel)) {
        return stop;
    }
    run = tool.add_key(session.fd(), kRecoverySlot, password, recovery, rules.cost);
    if (run.outcome != LuksOutcome::Done) {
        return refused(run.reason);
    }
    const Status alone = session.hold_lease();
    if (!alone) {
        return refused(alone.error().message);
    }
    header = read_checked_header(session.fd(), rules.floor, LuksSlots::Both, uuid);
    if (!header) {
        return refused(header.error().message);
    }
    session.facts() = ContainerFacts{uuid, digits, std::move(header).value(), false, false};
    const Status named = session.give_name(container_file_name(digits));
    if (!named) {
        return refused(named.error().message);
    }
    // Once both keys are in and the file has its name, so no make leaves a backup of no container.
    const std::string backup = back_up(session, container_file_name(digits));
    if (!backup.empty()) {
        return refused(backup);
    }
    if (cancelled(cancel)) {
        return stop;
    }
    const UdisksStatus attached = session.attach();
    if (!attached) {
        return udisks_error(attached.error());
    }
    if (cancelled(cancel)) {
        return stop;
    }
    const UdisksStatus unlocked = session.unlock(password);
    if (!unlocked) {
        return udisks_error(unlocked.error());
    }
    // The file system takes a UUID derived from the container's, so the guard can find gvfs's
    // notes of it by the project list alone, even once the drive is locked.
    const UdisksStatus formatted = session.client().format_ext4(
        session.cleartext(), session.facts().digits, container_fs_uuid(session.facts().uuid));
    if (!formatted) {
        return udisks_error(formatted.error());
    }
    if (std::optional<ContainerError> error = mount_container(session, rules, cancel)) {
        return error;
    }
    const Status made = create_encrypted_project(session, name);
    if (!made) {
        return refused(made.error().message);
    }
    return std::nullopt;
}

} // namespace

MakeOutcome make_container(const UdisksClient& client, const std::string& folder,
                           std::uint64_t size, const std::string& name, std::string_view password,
                           const KeyRules& rules, const ContainerProgress& progress,
                           const std::atomic<bool>* cancel) {
    // 1. No core dump of this process may hold a key from here on.
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    // 2. Everything that can refuse at once.
    if (dbus_debug_prints_messages(g_getenv("G_DBUS_DEBUG"))) {
        return stopped(folder, ContainerFailure::Refused, kDbusDebugReason);
    }
    if (vermilion::encrypted_place(folder,
                                   rules.kernel)) { // a project inside another: refused (R1f-4 (c))
        return stopped(folder, ContainerFailure::Refused, kInsideEncryptedReason);
    }
    if (!is_password_allowed(password)) {
        MakeOutcome outcome;
        outcome.message = kPasswordRuleMessage;
        return outcome;
    }
    if (!is_project_name(name)) {
        return stopped(folder, ContainerFailure::Refused, "not a project name");
    }
    const Result<LuksTool> tool = rules.find_tool();
    if (!tool) {
        return stopped(folder, ContainerFailure::Refused, tool.error().message);
    }
    Result<std::string> key = make_recovery_key(rules.sources);
    if (!key) {
        return stopped(folder, ContainerFailure::Refused, key.error().message);
    }
    const WipedText recovery{std::move(key).value()};
    // 3. The file, named by a new UUID until the name is free.
    std::string uuid;
    std::string path = folder;
    std::optional<ContainerFile> file;
    for (int tries = 0; !file && tries < kMakeTries; ++tries) {
        const Result<std::string> made_uuid = make_container_uuid(rules.sources);
        if (!made_uuid) {
            return stopped(folder, ContainerFailure::Refused, made_uuid.error().message);
        }
        uuid = made_uuid.value();
        const std::string file_name = container_file_name(container_digits(uuid));
        path = folder + "/" + file_name;
        Result<std::optional<ContainerFile>> made = ContainerFile::make(
            folder, file_name, size, progress, cancel, rules.file_system, rules.least_bytes);
        if (!made) {
            MakeOutcome outcome;
            outcome.failure =
                cancelled(cancel) ? ContainerFailure::Cancelled : ContainerFailure::Refused;
            outcome.message = made.error().message;
            return outcome;
        }
        file = std::move(made).value();
    }
    if (!file) {
        return stopped(path, ContainerFailure::Refused, g_strerror(EEXIST));
    }
    // 4. to 7. From here on, every failure locks, detaches and removes the file.
    struct stat made {};
    ::fstat(file->fd(), &made);
    ContainerSession session(client, std::move(*file));
    if (const std::optional<ContainerError> error = make_inside(
            session, tool.value(), uuid, password, recovery.text, name, rules, cancel)) {
        return undone(session, path, made, *error);
    }
    session.end_lease();
    MakeOutcome outcome;
    outcome.recovery_key = show_recovery_key(recovery.text);
    outcome.session.emplace(std::move(session));
    return outcome;
}

ChangeOutcome grow_container(ContainerSession& session, std::uint64_t size,
                             std::string_view password, const OpenRules& rules,
                             const ContainerProgress& progress, const std::atomic<bool>* cancel) {
    const auto failed = [&session](ContainerFailure failure, const std::string& reason) {
        return ChangeOutcome{false, failure, "Could not grow " + session.path() + ": " + reason};
    };
    ContainerFile* file = session.file();
    if (file == nullptr || session.cleartext().empty()) {
        return failed(ContainerFailure::Refused, kNotOpenReason);
    }
    if (dbus_debug_prints_messages(g_getenv("G_DBUS_DEBUG"))) {
        return failed(ContainerFailure::Refused, kDbusDebugReason);
    }
    // 1. The file.
    if (size != file->size()) {
        const Status grown =
            file->grow(size, progress, cancel, rules.file_system, rules.least_bytes);
        if (!grown) {
            return {false,
                    cancelled(cancel) ? ContainerFailure::Cancelled : ContainerFailure::Refused,
                    grown.error().message};
        }
    }
    // 2. to 5. The devices, the header looked at before and after udisks' cryptsetup reads it.
    // A grow writes nothing in the header area, so the header backup stays as it is: the segment's
    // size is "dynamic" (check_luks_json() holds it to that), and for such a segment cryptsetup's
    // resize, which udisks runs, reloads the device-mapper table and writes no metadata
    // (crypt_resize(), cryptsetup 2.7.0, which refuses a segment of static size). Step 4 refuses
    // a header that changed all the same.
    const UdisksClient& client = session.client();
    Status same = check_unchanged(session.fd(), session.facts().header);
    if (!same) {
        return failed(ContainerFailure::Refused, same.error().message);
    }
    const UdisksStatus resized = client.resize_encrypted(session.loop(), 0, password);
    if (!resized) {
        return failed(failure_of(resized.error()), resized.error().reason);
    }
    same = check_unchanged(session.fd(), session.facts().header);
    if (!same) {
        return failed(ContainerFailure::Refused, same.error().message);
    }
    const UdisksStatus grown = client.resize_filesystem(session.cleartext(), 0);
    if (!grown) {
        return failed(failure_of(grown.error()), grown.error().reason);
    }
    return {true, ContainerFailure::Refused, ""};
}

bool should_offer_to_grow(std::uint64_t free_bytes, std::uint64_t size_bytes) {
    return free_bytes < size_bytes / 10;
}

} // namespace madder
