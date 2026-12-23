// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The login check: the person's containers that udisks shows unlocked and no IDE has open, found
// for the guard to lock, and the traces of every encrypted project on the IDE's list cleaned.

#pragma once

#include <sys/types.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps/vermilion-guard/lock_steps.h"
#include "apps/vermilion-guard/trace_cleaning.h"
#include "project/guard_protocol.h"
#include "project/project_list.h"
#include "project/udisks_client.h"

namespace vermilion {

class SystemdUser;

// Whether udisks answers and no longer lists the device `cleartext`: a read of it that failed met a
// container being locked. False when udisks cannot be asked.
bool has_gone(const UdisksClient& udisks, const std::string& cleartext);

// The person's containers that udisks shows unlocked (blocking): each unlocked loop device `uid`
// attached that is a container of Vermilion's by its UUIDs (UdisksClient::container_uuid(), which
// hold when its file is renamed, S3a-4), or whose file is named as one (is_container_file_name(); a
// file deleted while open by its name before the kernel's " (deleted)"); and one by its UUIDs that
// udisks shows as root's, as it does once an open file was renamed, when it is mounted where udisks
// mounts this user's drives. Any other image is no business of the guard's. As a GuardContainer:
// its file as the kernel names it, its device and inode 0 (the file is never looked at, so that a
// container on a network share that does not answer cannot hold the check, R2-2), loop, cleartext
// device (also its filesystem), first mount point (empty when not mounted), digits and file system
// UUID (IdUUID). One whose cleartext device goes meanwhile (locked by another at that moment) is
// passed over; any other udisks read that fails fails the whole find (R3-12).
UdisksResult<std::vector<GuardContainer>> find_unlocked_containers(const UdisksClient& udisks,
                                                                   uid_t uid);

// The encrypted projects on the IDE's list: the [ide] projects of `state_dir`/vermilion/state.ini
// (load_projects()); none when it cannot be read. It reads a file: run it off the main loop.
std::vector<KnownProject> listed_encrypted_projects(const std::string& state_dir);

// The cleaning in `folders` of the traces of `projects` but those whose digits are in `skip` (the
// containers open now, which are cleaned at their own lock): the URI prefixes of the places udisks
// mounts each for `user` (drive_mount_points(); the numbered names udisks gives when a name is
// taken match them too, uri_is_under_numbered()), and its file system's UUID derived from its own
// (container_fs_uuid()), by which gvfs names its notes.
TraceWork listed_trace_work(const TraceFolders& folders, const std::string& user,
                            const std::vector<KnownProject>& projects,
                            const std::vector<std::string>& skip);

// What a login check found and cleaned.
struct LoginSweepReport {
    // Unlocked and open in no IDE: the caller locks each (SecureLock, LockReason::LoginCheck).
    std::vector<GuardContainer> unclaimed;
    std::string error;         // udisks could not be asked: why (nothing was found)
    int traces_removed = 0;    // thumbnails, gvfs files and recent items
    std::string trace_message; // when a recently used files list could not be cleaned
};

// One login check, driven on the main loop of the thread that starts it, which it never holds:
// the find (tools.find_unlocked) on a worker; back on the main loop the listed projects' traces
// are cleaned, in each of the folder sets, by a job of their own on a worker (tools.clean) that
// nothing waits for, and the containers `claimed` does not claim go to `found`, which ends the
// check. Destroying it gives the check up: nothing more is told but `cleaned`. Not copyable.
class LoginSweep {
public:
    // Whether a registered IDE has the container open now; asked on the main loop.
    using Claimed = std::function<bool(const GuardContainer& found)>;
    // The containers to lock (`unclaimed`), or why udisks could not be asked (`error`): the end of
    // the check; it may destroy the sweep.
    using Found = std::function<void(const LoginSweepReport& report)>;
    // The cleaning's end (`traces_removed`, `trace_message`), later, on the main loop, even when
    // the sweep has gone: it checks first that its own object still lives.
    using Cleaned = std::function<void(const LoginSweepReport& report)>;

    // A check of the containers of `uid`, named `user` in udisks' mount folders, through `tools`'
    // find_unlocked and clean; `systemd` (may be null) stops gvfs's metadata daemon before its
    // notes are deleted.
    LoginSweep(UdisksClient udisks, std::shared_ptr<const SystemdUser> systemd, uid_t uid,
               std::string user, LockTools tools);
    ~LoginSweep() = default;
    LoginSweep(const LoginSweep&) = delete;
    LoginSweep& operator=(const LoginSweep&) = delete;

    // Starts it, once. `folders`: those of the registered IDEs, or the guard's own when none is
    // registered; none: nothing is cleaned, and `cleaned` never comes. `skip`: the digits of the
    // containers open now.
    void start(std::vector<TraceFolders> folders, std::vector<std::string> skip, Claimed claimed,
               Found found, Cleaned cleaned);

private:
    struct Job;

    std::shared_ptr<Job> job_;
    std::shared_ptr<char> alive_ = std::make_shared<char>();
};

} // namespace vermilion
