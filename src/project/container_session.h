// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// An encrypted project's container while it is attached: what udisks attached, unlocked and
// mounted, each recorded as it happens, and the one place that undoes it all, at a lock and on any
// failure of the open.

#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "project/container_checks.h"
#include "project/container_file.h"
#include "project/udisks_client.h"

namespace vermilion {

// How an operation on a container failed, as the IDE tells the cases apart.
enum class ContainerFailure {
    Refused,         // a check refused it, or anything else failed: the message says what
    WrongKey,        // the password or recovery key is wrong
    AlreadyUnlocked, // it was unlocked outside Vermilion: lock_outside() locks it
    NotAuthorized,   // no session at this computer's screen
    NoUdisks,        // udisks is not running
    Busy,            // a program still uses a file in it
    Cancelled,
};

// The ContainerFailure of a udisks failure.
ContainerFailure failure_of(const UdisksError& error);

// REASON of a lock that left the loop device attached (udisks refuses to detach it once its file
// was moved or renamed, unless the loop goes by itself).
inline constexpr const char* kStillAttachedReason =
    "its file was moved or renamed while it was open, so the system keeps it attached until an "
    "administrator detaches it or the computer restarts";

// What a lock did.
struct LockReport {
    bool locked = false; // its cleartext device has gone: nothing of the project can be read
    ContainerFailure failure = ContainerFailure::Refused; // when not locked
    // The REASON of "Could not lock PATH: REASON" when not locked; when locked, empty, or
    // kStillAttachedReason. Never a secret.
    std::string reason;
};

// What became of the container's header backup (header_backup.h) at its open, its make, or the
// last change of its keys.
enum class HeaderBackup {
    Missing, // none beside it matches its header, and none could be written: the IDE says so
    Kept,    // the one beside it matches its header, or was written into it (header_restored)
    Written, // written from its header: there was none, or an older one, or not one of its own
};

// What the open learned of the container, beyond what is attached.
struct ContainerFacts {
    std::string uuid;
    std::string digits;
    std::string header;              // the kLuksHeaderBytes checked, compared at every re-check
    bool read_only = false;          // its root folder is another user's
    bool needs_new_password = false; // only the recovery key's slot is left (a reset cut short)
    HeaderBackup header_backup = HeaderBackup::Missing;
    // Its header backup was written into it at the open (settle_header()): a change of its keys,
    // or a write of its header, was cut short. The IDE says so.
    bool header_restored = false;
};

// A container file and what udisks did with it: attached as a loop device, unlocked, mounted.
// Each step records what it made, so that closing undoes exactly that, the lease on the file
// released before its descriptor is closed. Unless release()d or locked
// by lock_container(), the destructor unmounts, locks and detaches what is left, as far as it can,
// and closes the descriptor: so the open stops nothing half done, however it returns. The session
// makes its calls on a reference of its own to the client's connection, so it may outlive the
// client. Not copyable; one thread at a time (the IDE's worker).
class ContainerSession {
public:
    ContainerSession(const UdisksClient& client, ContainerFile file);
    ContainerSession(ContainerSession&& other) noexcept;
    ContainerSession& operator=(ContainerSession&&) = delete;
    ContainerSession(const ContainerSession&) = delete;
    ContainerSession& operator=(const ContainerSession&) = delete;
    ~ContainerSession();

    // Takes the FileLease on the file, held until end_lease() or the close: an error with
    // kOtherProgramReason while another program has the file open.
    Status hold_lease();
    // Whether another program opened the file since the lease was taken.
    bool lease_broken() const { return lease_ && lease_->broken(); }
    void end_lease() { lease_.reset(); }

    // The make's step before LoopSetup: ContainerFile::give_name(`name`), and path() is then the
    // file's own name, which the loop device shows.
    Status give_name(const std::string& name);
    // LoopSetup of the file's descriptor: the loop object.
    UdisksStatus attach();
    // Unlock of the loop with `secret`, then SetAutoclear, so that the loop goes by itself at Lock
    // even if the file is renamed meanwhile (set before Unlock, it would go at once).
    // When LoopSetup or Unlock times out, udisks may still be doing it: the close then asks for a
    // Lock of the loop, which udisks holds until the Unlock has ended (2.10.1, 2.10.91, 2.11.2),
    // and waits for its answer however long that takes, on the session's own connection (udisks
    // drops a held Lock once its caller has left the bus: pass 3, R-1); then it locks and detaches
    // every loop it finds of the file by its BackingFile.
    UdisksStatus unlock(std::string_view secret);
    // SetLabel of the cleartext device to `label`, then Mount: the mount point.
    UdisksStatus mount(const std::string& label);

    const std::string& path() const { return path_; } // the file where it really is
    int fd() const { return file_ ? file_->fd() : -1; }
    ContainerFile* file() { return file_ ? &*file_ : nullptr; } // null once closed
    const std::string& loop() const { return loop_; }
    const std::string& cleartext() const { return cleartext_; }
    const std::string& mount_point() const { return mount_point_; }
    const UdisksClient& client() const { return client_; }
    ContainerFacts& facts() { return facts_; }
    const ContainerFacts& facts() const { return facts_; }

    // The caller keeps the container open: the destructor leaves it as it is, and closes only the
    // descriptor. Everything above still reads.
    void release() { armed_ = false; }

private:
    friend LockReport lock_container(ContainerSession& session);
    LockReport close();

    UdisksClient client_; // the caller's connection, one more reference to it
    std::optional<ContainerFile> file_;
    std::optional<FileLease> lease_; // after file_, so that it goes first
    std::string path_;
    std::string loop_;
    std::string cleartext_;
    std::string mount_point_;
    ContainerFacts facts_;
    bool late_ = false; // LoopSetup or Unlock timed out: udisks may still be doing it
    bool armed_ = true;
};

// Closes the container: Unmount (not forced: Busy, with nothing changed, while a program uses a
// file in it; the caller decides), Lock, then the loop detached while its BackingFile is still
// exactly this file (empty: it has gone by itself; never a loop that shows another file), and the
// descriptor closed. A Delete refused after Lock, of a loop that has not gone 3 s later, is
// still `locked`, with kStillAttachedReason. A failure leaves the session as far as it got, so it
// can be called again.
LockReport lock_container(ContainerSession& session);

// The loop devices of the container file `file` (links above its name resolved): those that udisks
// shows with that file, and those with its digits' container unlocked over them, whatever udisks
// calls their file: one renamed while it was open and named so again has another there (S3a-4).
UdisksResult<std::vector<std::string>> loops_of_container(const UdisksClient& client,
                                                          const std::string& file);

// Locks the container file `path` found already unlocked outside Vermilion (open_container()'s
// AlreadyUnlocked): for each loop device of that file (links above its name resolved), its file
// system unmounted if mounted (not forced), the cleartext device locked and the loop detached, as
// lock_container() does. `locked` with nothing done when loops_of_container() gives none.
LockReport lock_outside(const UdisksClient& client, const std::string& path);

} // namespace vermilion
