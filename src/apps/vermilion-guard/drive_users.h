// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The programs that keep an open encrypted project's file system busy, found in /proc, so that the
// guard can ask them to quit before it locks the project.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace vermilion {

// What of a process holds the file system: any of these, or'd together in DriveUser::holds.
enum DriveHold : unsigned {
    kHoldFolder = 1u << 0,  // its working folder is on it
    kHoldRoot = 1u << 1,    // its root folder is on it
    kHoldFile = 1u << 2,    // it has a file of it open
    kHoldMap = 1u << 3,     // it has a file of it mapped into its memory
    kHoldProgram = 1u << 4, // its program file is on it (/proc/PID/exe)
    kHoldSocket = 1u << 5,  // it has a socket bound to a file on it
};

// A process of the person that holds the file system.
struct DriveUser {
    pid_t pid = 0;
    // Its name as the kernel keeps it: 15 bytes at most, any byte but NUL, chosen by the program
    // itself. Clean it before it is shown.
    std::string comm;
    // Field 22 of /proc/PID/stat, in clock ticks after the boot: with the pid, it names this one
    // process, never another that later takes its pid.
    std::uint64_t start_time = 0;
    unsigned holds = 0; // DriveHold flags, at least one
};

// What find_drive_users() found.
struct DriveUsers {
    std::vector<DriveUser> users; // the person's processes that hold it, in /proc's order
    // Processes of other accounts seen holding it. Vermilion cannot end them; it sees only those
    // whose files it may look into, which for an ordinary person is none.
    int others = 0;
    // The person's processes whose files this process may not look into (dumping turned off, as
    // the IDE does at its first encrypted project, or a set-user-ID program): any of them may hold
    // it. The IDE itself is counted here once it has opened an encrypted project.
    int hidden = 0;
    // Whether every process was looked at, or passed over as hidden: false when the time was over
    // before, and another scan goes on with the rest (DriveFinder).
    bool complete = true;
};

// The REASON of find_drive_users()'s error for a device 0.
inline constexpr const char* kNoDeviceReason = "the device 0 names no drive";

// The two fields of a /proc/PID/stat line that the guard needs.
struct ProcStat {
    std::string comm;
    std::uint64_t start_time = 0;
};

// The comm (field 2) and start time (field 22) of `text`, a /proc/PID/stat line. The comm is
// between the first "(" and the last ")", since it may hold spaces and parentheses itself; the
// fields after it are counted from that ")". None when the line is not in that form.
std::optional<ProcStat> parse_proc_stat(std::string_view text);

// PROC/PID/stat read and parsed; none when it cannot be read (the process has ended) or is not in
// the kernel's form.
std::optional<ProcStat> read_proc_stat(const std::string& proc_root, pid_t pid);

// The device of a /proc/PID/maps line that maps a file: its fourth field, MAJ:MIN in hex. None when
// the line has no such field, or no fifth field (the inode) other than 0: a map of no file (the
// stack, an anonymous map) holds no file system.
std::optional<dev_t> maps_line_device(std::string_view line);

// Every process of `uid` but this one that holds the file system on `device` (stat()'s st_dev of a
// file on it): its working folder, its root folder, its program, an open file (/proc/PID/fd/N
// followed to the file, or the file system's own block device), a socket bound on it (sockets are
// unseen when the kernel cannot list them: drive_sockets.h) or a memory map (the device of a
// /proc/PID/maps line) is on it, also when only one of its threads holds it (PROC/PID/task/TID: a
// thread with folders or a descriptor table of its own, or the threads that run on after the main
// thread has ended). A process is the uid's when its /proc/PID folder is the uid's, which the
// kernel gives the effective user ID. Its stat line is read before anything else, so a start time
// never belongs to a process that took the pid after the one whose holds were seen. A link that
// cannot be followed holds nothing, and the rest of the process is still looked at; a process that
// ends during the scan is left out. A process of another account is only counted, in `others`;
// one of the uid that holds nothing this process could see, and that it was not allowed to look
// into, in `hidden`. Files are looked at from what the kernel already has, so most network and
// FUSE file systems that do not answer cannot stall the scan; a lock uses DriveFinder, which no
// file system can. `proc_root` is "/proc" but in tests.
// An error, "Could not look at the running programs: REASON", when it cannot be listed, or with
// kNoDeviceReason when `device` is 0, which names no file system (every process would match).
Result<DriveUsers> find_drive_users(dev_t device, uid_t uid,
                                    const std::string& proc_root = "/proc");

// A scan that has begun: the processes there are but this one, and the look at one of them, which
// gives what find_drive_users() would of it alone, and calls `goes_on` after each of its steps (a
// descriptor, a link, the maps). A step need not end: a file that a process has on a file system
// whose server is gone can hold one for good (9p, and others that ask their server whatever they
// are told), as the memory maps of a process stuck in the kernel can. Looks may run side by side.
struct DriveScan {
    using GoesOn = std::function<void()>;
    std::vector<pid_t> pids;
    std::function<DriveUsers(pid_t pid, const GoesOn& goes_on)> look;
};

// Begins the scan that find_drive_users() makes; its errors are that one's. It reads only what the
// kernel has in memory.
Result<DriveScan> start_drive_scan(const std::vector<dev_t>& devices, uid_t uid,
                                   const std::string& proc_root = "/proc");

// The same for the file systems on any of `devices` (a drive and the file systems mounted inside
// it), in one look at each process: a process is listed once, with what of it holds any of them.
// Refused with kNoDeviceReason when one of them is 0.
Result<DriveUsers> find_drive_users(const std::vector<dev_t>& devices, uid_t uid,
                                    const std::string& proc_root = "/proc");

} // namespace vermilion
