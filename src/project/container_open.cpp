// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The open of a container, step by step, in the order container_open.h gives.

#include "project/container_open.h"

#include <glib.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "project/container_backup.h"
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

// Steps 7 and 12: nobody opened the file, and the header and the data's start are as checked.
std::optional<ContainerError> check_still_same(const ContainerSession& session) {
    if (session.lease_broken()) {
        return ContainerError{ContainerFailure::Refused, kOtherProgramReason};
    }
    const Status same = check_unchanged(session.fd(), session.facts().header);
    if (!same) {
        return ContainerError{ContainerFailure::Refused, same.error().message};
    }
    return std::nullopt;
}

// Step 4: no loop device has the file already.
std::optional<ContainerError> unlocked_outside(const UdisksClient& client,
                                               const std::string& file) {
    const UdisksResult<std::vector<std::string>> loops = loops_of_container(client, file);
    if (!loops) {
        return udisks_error(loops.error());
    }
    if (!loops.value().empty()) {
        return ContainerError{ContainerFailure::AlreadyUnlocked, kAlreadyUnlockedReason};
    }
    return std::nullopt;
}

// The plain recovery key, wiped when the open ends.
struct PlainKey {
    std::string text;
    ~PlainKey() { explicit_bzero(text.data(), text.size()); }
};

OpenOutcome stopped(const std::string& path, ContainerFailure failure, const std::string& reason) {
    OpenOutcome outcome;
    outcome.failure = failure;
    outcome.message = "Could not open " + path + ": " + reason;
    return outcome;
}

// A failure once the session exists: it is locked at once, and the message says if that failed.
OpenOutcome refused(ContainerSession& session, const std::string& path,
                    const ContainerError& error) {
    OpenOutcome outcome = stopped(path, error.failure, error.reason);
    const LockReport undone = lock_container(session);
    if (!undone.locked) {
        outcome.message += "; it could not be locked again: " + undone.reason;
    }
    return outcome;
}

} // namespace

std::optional<ContainerError> mount_container(ContainerSession& session, const OpenRules& rules,
                                              const std::atomic<bool>* cancel) {
    if (std::optional<ContainerError> changed = check_still_same(session)) {
        return changed;
    }
    const UdisksClient& client = session.client();
    const UdisksResult<std::string> type = client.id_type(session.cleartext());
    if (!type) {
        return udisks_error(type.error());
    }
    if (type.value() != "ext4") {
        return ContainerError{ContainerFailure::Refused, kNotExt4Reason};
    }
    if (cancelled(cancel)) {
        return ContainerError{ContainerFailure::Cancelled, kContainerCancelledReason};
    }
    const UdisksStatus mounted = session.mount(session.facts().digits);
    if (!mounted) {
        return udisks_error(mounted.error());
    }
    const UdisksResult<dev_t> device = client.device_number(session.cleartext());
    if (!device) {
        return udisks_error(device.error());
    }
    const Result<std::string> table = rules.mount_table();
    if (!table) {
        return ContainerError{ContainerFailure::Refused, table.error().message};
    }
    const Status placed = check_mount(session.mount_point(), session.facts().digits, device.value(),
                                      rules.places, table.value());
    if (!placed) {
        return ContainerError{ContainerFailure::Refused, placed.error().message};
    }
    if (std::optional<ContainerError> changed = check_still_same(session)) {
        return changed;
    }
    struct stat root {};
    if (::stat(session.mount_point().c_str(), &root) != 0) {
        return ContainerError{ContainerFailure::Refused, g_strerror(errno)};
    }
    session.facts().read_only = root.st_uid != rules.owner;
    return std::nullopt;
}

OpenOutcome open_container(const UdisksClient& client, const std::string& path, ContainerKey key,
                           std::string_view secret, const OpenRules& rules,
                           const std::atomic<bool>* cancel) {
    // 1. No core dump of this process may hold the key from here on, and GDBus prints nothing.
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    if (dbus_debug_prints_messages(g_getenv("G_DBUS_DEBUG"))) {
        return stopped(path, ContainerFailure::Refused, kDbusDebugReason);
    }
    g_autofree char* folder = g_path_get_dirname(path.c_str());
    if (vermilion::encrypted_place(folder,
                                   rules.kernel)) { // a project inside another: refused (R1f-4 (c))
        return stopped(path, ContainerFailure::Refused, kInsideEncryptedReason);
    }
    PlainKey recovery;
    if (key == ContainerKey::RecoveryKey) {
        Result<std::string> read = read_recovery_key(secret);
        if (!read) {
            OpenOutcome outcome;
            outcome.failure = ContainerFailure::WrongKey;
            outcome.message = kNotRecoveryKeyMessage;
            return outcome;
        }
        recovery.text = std::move(read).value();
        secret = recovery.text;
    }
    // 2. The one descriptor, and the lease on it.
    Result<ContainerFile> file = ContainerFile::open(path, rules.file_system, rules.least_bytes);
    if (!file) {
        OpenOutcome outcome;
        outcome.message = file.error().message;
        return outcome;
    }
    ContainerSession session(client, std::move(file).value());
    const Status alone = session.hold_lease();
    if (!alone) {
        // A loop device of the file holds it open too: then it was unlocked outside Madder.
        const std::optional<ContainerError> outside = unlocked_outside(client, session.path());
        const bool attached = outside && outside->failure == ContainerFailure::AlreadyUnlocked;
        return stopped(path, attached ? outside->failure : ContainerFailure::Refused,
                       attached ? outside->reason : alone.error().message);
    }
    // 3. The header area settled with its backup beside it, then the header, as Madder makes
    // it, and kept.
    const Result<HeaderSettled> settled = settle_header(*session.file(), rules.floor);
    if (!settled) {
        return stopped(path, ContainerFailure::Refused, settled.error().message);
    }
    Result<std::string> header = read_header_bytes(session.fd());
    if (!header) {
        return stopped(path, ContainerFailure::Refused, header.error().message);
    }
    Result<LuksHeader> checked = check_luks_header(header.value(), rules.floor, LuksSlots::Both);
    bool reset_cut_short = false;
    if (!checked) {
        Result<LuksHeader> recovery_only =
            check_luks_header(header.value(), rules.floor, LuksSlots::RecoveryOnly);
        if (!recovery_only) {
            return stopped(path, ContainerFailure::Refused, checked.error().message);
        }
        if (key == ContainerKey::Password) {
            return stopped(path, ContainerFailure::Refused, kResetCutShortReason);
        }
        checked = std::move(recovery_only);
        reset_cut_short = true;
    }
    if (session.lease_broken()) {
        return stopped(path, ContainerFailure::Refused, kOtherProgramReason);
    }
    session.facts() = ContainerFacts{
        checked.value().uuid, checked.value().digits, std::move(header).value(), false,
        reset_cut_short,      settled.value().backup, settled.value().restored};
    // 4. Never a container someone else unlocked.
    if (const std::optional<ContainerError> outside = unlocked_outside(client, session.path())) {
        return stopped(path, outside->failure, outside->reason);
    }
    // 5. and 6. Attached and unlocked: from here on, every failure locks and detaches.
    if (cancelled(cancel)) {
        return stopped(path, ContainerFailure::Cancelled, kContainerCancelledReason);
    }
    const UdisksStatus attached = session.attach();
    if (!attached) {
        return refused(session, path, udisks_error(attached.error()));
    }
    if (cancelled(cancel)) {
        return refused(session, path, {ContainerFailure::Cancelled, kContainerCancelledReason});
    }
    const UdisksStatus unlocked = session.unlock(secret);
    if (!unlocked) {
        return refused(session, path, udisks_error(unlocked.error()));
    }
    // 7. to 13.
    if (std::optional<ContainerError> error = mount_container(session, rules, cancel)) {
        return refused(session, path, *error);
    }
    session.end_lease();
    OpenOutcome outcome;
    outcome.session.emplace(std::move(session));
    return outcome;
}

} // namespace madder
