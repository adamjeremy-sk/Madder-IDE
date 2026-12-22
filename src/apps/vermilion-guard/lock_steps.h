// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The steps of one container's lock, each blocking, run off the main loop by SecureLock: the
// container found again, its crash note, the programs and mounts that hold its drive ended and
// undone, its unmount (by force when it stays busy), and its Lock with its loop detached.

#pragma once

#include <sys/types.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "apps/vermilion-guard/crash_note.h"
#include "apps/vermilion-guard/drive_finder.h"
#include "apps/vermilion-guard/drive_users.h"
#include "apps/vermilion-guard/ide_process.h"
#include "apps/vermilion-guard/inner_mounts.h"
#include "apps/vermilion-guard/opening.h"
#include "apps/vermilion-guard/program_ending.h"
#include "apps/vermilion-guard/session_core.h"
#include "apps/vermilion-guard/trace_cleaning.h"
#include "core/mount_table.h"
#include "project/guard_protocol.h"
#include "project/udisks_client.h"

namespace vermilion {

// Why a container is locked.
enum class LockReason { Idle, Sleep, Shutdown, Logout, Crash, WorkLimit, LoginCheck };

// The grace programs get after SIGTERM before SIGKILL: kSleepEndGraceMs at sleep and shutdown,
// kEndGraceMs for the rest.
int end_grace_ms(LockReason reason);

// The parts of a lock that reach other processes and the system, given to it, so that tests give
// fakes that never touch a process they did not start.
struct LockTools {
    // The person's programs that hold a file system on any of the devices, within a time that is
    // short when `hurried` (DriveFinder::find(), one finder for all locks).
    std::function<Result<DriveUsers>(const std::vector<dev_t>& devices, bool hurried)> find_users;
    // Ends exactly the programs given, with that grace (end_programs()).
    std::function<EndReport(const std::vector<DriveUser>& to_end, int grace_ms)> end_users;
    // Ends the IDE through the pidfd taken at its registration (end_by_pidfd()).
    std::function<bool(int pidfd, int grace_ms)> end_ide;
    // The mount table (mount_table_now()).
    std::function<Result<std::vector<MountEntry>>()> read_mounts;
    // Unmounts the person's FUSE mount (run_fusermount()).
    FuseUnmount fuse_unmount;
    // The login check's find of the unlocked containers (find_unlocked_containers()).
    std::function<UdisksResult<std::vector<GuardContainer>>(const UdisksClient& udisks, uid_t uid)>
        find_unlocked;
    // The check of a container an IDE says it opened (check_container_with_udisks()).
    std::function<Status(const GuardContainer& container, const UdisksClient& udisks, uid_t uid)>
        check_container;
    // The number of the opening whose cleartext device udisks calls so (opening_number_of()).
    OpeningNumber opening_number;
    // One cleaning of the traces (clean_traces()).
    std::function<TraceReport(const TraceWork& work, const SystemdUser* systemd, int stop_wait_ms)>
        clean;
};

// The real ones, for the person `uid`.
LockTools real_lock_tools(uid_t uid);

// This process's mount table: read_mount_table() (container_checks.h) through parse_mount_table().
Result<std::vector<MountEntry>> mount_table_now();

// Whose an open project is while a lock of it runs: the lock's from the moment it begins to undo
// the drive's mounts, or an IDE's that has opened the project before that, for which the service
// gives the lock up. Whichever comes first stands; the lock's worker and the main loop may ask at
// the same time.
class DriveTurn {
public:
    bool take() { return change(Whose::Locks) || whose_ == Whose::Locks; }  // false: given up
    bool give_up() { return change(Whose::Ides) || whose_ == Whose::Ides; } // false: taken
    bool is_given_up() const { return whose_ == Whose::Ides; }
    // The lock undid nothing after all (udisks refused), and starts again later.
    void give_back() {
        Whose locks = Whose::Locks;
        whose_.compare_exchange_strong(locks, Whose::Nobodys);
    }

private:
    enum class Whose { Nobodys, Locks, Ides };
    bool change(Whose to) {
        Whose nobodys = Whose::Nobodys;
        return whose_.compare_exchange_strong(nobodys, to);
    }
    std::atomic<Whose> whose_{Whose::Nobodys};
};

// One container to lock, and what the lock may do.
struct LockRequest {
    // The container as the IDE registered it and the guard checked it with udisks, or as the
    // login check found it.
    GuardContainer container;
    LockReason reason = LockReason::Idle;
    uid_t uid = 0; // the person, whose loops and FUSE mounts these are
    // The IDE that has it open, or that left it: what it said decides, at the moment its end is
    // due, whether it is spared (IdeProcess); null when there is none.
    std::shared_ptr<IdeProcess> ide;
    SessionCore core;               // never ended
    TraceFolders folders;           // where its traces are cleaned
    std::optional<CrashNote> crash; // written into the drive before its unmount
    // Set while the lock runs (SecureLock::hurry(), R2-6): from then on its steps go as at sleep;
    // null: never.
    std::shared_ptr<const std::atomic<bool>> hurried;
    std::shared_ptr<DriveTurn> turn; // SecureLock's; null: the lock's
};

// Whether `request`'s lock goes as at sleep and shutdown (logind waits about 5 s): its reason, or
// it was hurried.
bool is_hurried(const LockRequest& request);

// What udisks shows of the container now.
struct DriveNow {
    std::string loop;      // its loop device; empty when the opening has gone
    std::string cleartext; // its unlocked device, which holds its file system; empty when locked
    std::vector<std::string> mount_points; // where that file system is mounted
    dev_t device = 0;                      // that file system's device number
    // Its file system's UUIDs: derived from the loop's LUKS UUID (container_fs_uuid()), as udisks
    // gives it, and the registered one; each once.
    std::vector<std::string> fs_uuids;
};

// The opening found again (blocking), when it is_still_open(): its loop, its cleartext device,
// mount points, device number and UUIDs; else a DriveNow with no loop. Never another loop that has
// the file: that is another opening (R4-1). Nor its own with nothing unlocked over it any more: it
// was locked elsewhere, the loop goes by itself, and one that is there still may be the project
// being opened again (R5-5).
UdisksResult<DriveNow> find_drive_now(const UdisksClient& udisks, const GuardContainer& container,
                                      const OpeningNumber& number = opening_number_of);

// What looking at the drive's holders found.
struct Holders {
    std::vector<ProgramName> ended; // ended during the look, in order
    std::vector<std::string> core;  // the session's core that holds it (never ended)
    std::vector<std::string> left;  // other programs still holding it at the last scan
    int others = 0;                 // other accounts' programs holding it
    int hidden = 0;                 // the person's programs Vermilion cannot look into
    bool looked = true;             // false when the running programs could not be listed
    bool complete = true; // false when the scan was cut short: the next one goes on (DriveFinder)
};

// Looks for the programs holding any of `devices` and ends those it may (not of `core`, nor `ide`,
// which may be null, unless it may_be_ended() by then), at most `rounds` times, scanning again
// after each ending (a child forked during a scan may have been missed); it stops early when a scan
// finds none to end. Once `hurried` is set (may be null), one round in all, with kSleepEndGraceMs
// at most; once `turn` (may be null too) is given up, no more are ended. With `unmount_next` there
// is no scan after the endings of sleep, whose time is short: the unmount comes first, and what
// still holds the drive is not known, so the result is not `complete`. What the last scan found
// stays in the result; programs' names are as their comm is, not yet made fit for a message.
Holders end_holders(const LockTools& tools, const std::vector<dev_t>& devices,
                    const SessionCore& core, const IdeProcess* ide, int grace_ms, int rounds,
                    const std::atomic<bool>* hurried = nullptr, const DriveTurn* turn = nullptr,
                    bool unmount_next = false);

// What the start of a lock did, up to the drive's unmount.
struct LockStart {
    DriveNow drive;
    std::vector<dev_t> devices;         // the drive's and those of the mounts inside it
    std::vector<InnerMount> inner_left; // mounts inside it that could not be undone
    Holders holders;                    // the last look at its holders
    bool forced = false;                // it stayed busy, so it was unmounted by force
    bool ide_ended = false;             // the IDE, which had not answered, was ended
    std::optional<UdisksError> failure; // udisks refused for another reason: nothing more is done
    std::string note_error;             // why the crash note could not be written, or empty
};

// The start of a lock (blocking): the container found again; its crash note written (at the
// registered mount when udisks lists it among the drive's mounts, else the first); what is
// mounted inside its drive found; its holders ended (end_holders()); its
// `turn` taken, or nothing more done when the lock was given up, or when the opening has gone
// meanwhile; the inner mounts undone; then Unmount, not forced. When that is Busy and the IDE
// may_be_ended(), it is ended through its pidfd, the holders ended again and Unmount tried again;
// when it is still Busy, it is unmounted by force. A drive not mounted but still unlocked
// (unmounted by force before) is not unmounted, and has no crash note or inner mounts, but its
// holders are found by its device's number and ended all the same. At sleep and shutdown (logind
// waits about 5 s), and from the moment the request is hurried (is_hurried(), looked at before
// each round and before the IDE's end), there is one round of endings with kSleepEndGraceMs, and a
// busy Unmount goes straight to the forced one, so that nothing new can enter whatever time is
// left; the IDE is ended after it, with the same grace (S3b-4).
LockStart start_lock(const LockRequest& request, const UdisksClient& udisks, const LockTools& tools,
                     int rounds);

// The holders and inner mounts looked at again while a lock waits after a forced unmount (one
// round of end_holders()); a loop inside the drive is undone again, a Foreign mount stays while the
// mount table still has it, and the rest went with the drive's unmount.
// First, whether it is_still_open(): when it is not, nothing is ended or undone, since what has the
// drive's names now is another opening. Then its file system mounted again meanwhile is unmounted
// again by force. Last, when the drive is still `held` with no program it can see there to be
// ended, the IDE is ended through its pidfd, if it may_be_ended() by now.
struct LookAgain {
    bool gone = false; // the opening is no longer there: it was locked meanwhile
    Holders holders;
    std::vector<InnerMount> inner_left;
    bool remounted = false; // it was mounted again, and unmounted again
    bool ide_ended = false; // the IDE was ended
};
LookAgain look_again(const LockRequest& request, const UdisksClient& udisks, const LockTools& tools,
                     const std::vector<dev_t>& devices, const std::vector<InnerMount>& inner_left,
                     bool held = false);

// What a Lock did.
struct LockAttempt {
    enum class Kind { Locked, Busy, Failed } kind = Kind::Failed;
    std::string message; // Locked: empty or kStillAttachedReason; Failed: why, for the IDE
    bool held = false;   // Busy: udisks found the device in use (not: could not be asked)
    bool gone = false;   // Locked: the opening was no longer there
};

// Locks the drive's cleartext device while the opening is_still_open() (else someone locked it
// meanwhile and there is nothing to do), then detaches the loop as lock_outside() does, waiting at
// most 3 s for a loop that goes by itself: Busy when udisks found the device busy (it tries for
// about 5 s first) or could not be asked what the loop holds (never taken as locked), Failed for
// any other refusal ("Could not lock the encrypted project: REASON").
LockAttempt lock_drive(const UdisksClient& udisks, const GuardContainer& container,
                       const DriveNow& drive, const OpeningNumber& number = opening_number_of);

// Why a lock waits, or'd together.
enum HeldBy : unsigned {
    kHeldByCore = 1u << 0,         // a program of the session's core holds it
    kHeldByStubborn = 1u << 1,     // a program that did not end holds it
    kHeldByOtherAccount = 1u << 2, // another account's program holds it
    kHeldByInnerMount = 1u << 3,   // something mounted inside it could not be undone
    kHeldUnseen = 1u << 4,         // Lock found it busy with no holder Vermilion can see
    // udisks refused the Lock for another reason than a busy drive, which is unmounted: SecureLock
    // tells udisks' words and tries again as for kHeldUnseen.
    kLockRefused = 1u << 5,
    // A step of the lock has not answered for a while: it hangs in the kernel or in udisks (a
    // container on a network share that is gone). First in the order of pending_message().
    kHeldSilent = 1u << 6,
    // The scan for its holders was cut short, and goes on: who holds it is not known yet.
    kStillLooking = 1u << 7,
};

// The causes `holders` and `inner_left` give: kHeldUnseen only when the scan failed, kStillLooking
// when it was cut short; never the refused Lock's.
unsigned held_by(const Holders& holders, const std::vector<InnerMount>& inner_left);

// The IDE's words for a lock that waits for `causes` (kHeldSilent first, then the first in the
// order of HeldBy), naming up to three of `holders`' programs, made fit by guard_text().
std::string pending_message(unsigned causes, const Holders& holders);

} // namespace vermilion
