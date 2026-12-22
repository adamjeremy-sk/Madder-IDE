// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The drive's users found in /proc: the folders, program, open files, sockets and memory maps of
// each process and of each of its threads compared with the drive's devices and bound sockets.

#include "apps/vermilion-guard/drive_users.h"

#include <dirent.h>
#include <fcntl.h>
#include <glib.h>
#include <linux/kcmp.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <memory>
#include <utility>

#include "apps/vermilion-guard/drive_sockets.h"

namespace vermilion {
namespace {

// What holds the drive: the devices of its file systems, and the sockets bound on them (sorted).
struct Drive {
    const std::vector<dev_t>& devices;
    const std::vector<std::uint64_t>& sockets;
    const DriveScan::GoesOn& goes_on; // called after each step that could wait
};

// What looking into a process found.
struct Look {
    unsigned holds = 0;  // DriveHold flags
    bool denied = false; // a link or file of it this process may not look into
};

// The number that is all of `text`, in `base`; none for an empty field, a sign, anything after the
// digits or a number too large for the type.
template <typename Number>
std::optional<Number> number_of(std::string_view text, int base) {
    Number value{};
    const char* end = text.data() + text.size();
    if (text.empty() || !g_ascii_isxdigit(text[0])) {
        return std::nullopt;
    }
    const auto [stop, error] = std::from_chars(text.data(), end, value, base);
    if (error != std::errc() || stop != end) {
        return std::nullopt;
    }
    return value;
}

// Whether a failure with `error` (an errno) means this process may not look.
bool denied(int error) {
    return error == EACCES || error == EPERM;
}

// Whether `device` is one of `devices`.
bool among(dev_t device, const std::vector<dev_t>& devices) {
    return std::find(devices.begin(), devices.end(), device) != devices.end();
}

// What of the drive the file `path` leads to (links followed) is: `hold` when it is on one of its
// file systems or is the device of one (a block device), kHoldSocket when it is a socket bound on
// it, else 0; in `holds`. 0, or the errno. The attributes the kernel has at hand are taken, so no
// file server is asked.
int hold_of(const std::string& path, unsigned hold, const Drive& drive, unsigned& holds) {
    struct statx info {};
    const int looked =
        ::statx(AT_FDCWD, path.c_str(), AT_STATX_DONT_SYNC, STATX_TYPE | STATX_INO, &info);
    const int error = looked != 0 ? errno : 0;
    drive.goes_on();
    if (error != 0) {
        return error;
    }
    const bool device = S_ISBLK(info.stx_mode) &&
                        among(makedev(info.stx_rdev_major, info.stx_rdev_minor), drive.devices);
    if (device || among(makedev(info.stx_dev_major, info.stx_dev_minor), drive.devices)) {
        holds |= hold;
    } else if (S_ISSOCK(info.stx_mode) &&
               std::binary_search(drive.sockets.begin(), drive.sockets.end(), info.stx_ino)) {
        holds |= kHoldSocket;
    }
    return 0;
}

// `hold` into `look` when the link `name` of `task` (PROC/PID or PROC/PID/task/TID) leads to the
// drive. A link that fails otherwise than denied holds nothing: its task or its process's main
// thread has ended, and the rest of the process is still looked at.
void look_at_link(const std::string& task, const char* name, unsigned hold, const Drive& drive,
                  Look& look) {
    const int error = hold_of(task + name, hold, drive, look.holds);
    look.denied = look.denied || denied(error);
}

// kHoldFile or kHoldSocket into `look` for each descriptor in the folder `fds` (the fd folder of a
// task) that leads to the drive. A descriptor closed meanwhile is passed over.
void look_at_files(const std::string& fds, const Drive& drive, Look& look) {
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(fds.c_str()), &::closedir);
    if (!dir) {
        look.denied = look.denied || denied(errno);
        return;
    }
    while (const dirent* entry = ::readdir(dir.get())) {
        if (entry->d_name[0] != '.') {
            hold_of(fds + "/" + entry->d_name, kHoldFile, drive, look.holds);
        }
    }
}

// kHoldMap into `look` when a line of the file `maps` (the maps of a task) is of one of `devices`.
// Whether it had any line: the maps of a main thread that has ended are empty.
bool look_at_maps(const std::string& maps, const std::vector<dev_t>& devices, Look& look) {
    g_autofree char* text = nullptr;
    gsize length = 0;
    g_autoptr(GError) error = nullptr;
    if (!g_file_get_contents(maps.c_str(), &text, &length, &error)) {
        const bool refused = error->code == G_FILE_ERROR_ACCES || error->code == G_FILE_ERROR_PERM;
        look.denied = look.denied || refused;
        return false;
    }
    std::string_view rest(text, length);
    while (!rest.empty()) {
        const std::size_t end = rest.find('\n');
        const std::optional<dev_t> device = maps_line_device(rest.substr(0, end));
        if (device && among(*device, devices)) {
            look.holds |= kHoldMap;
            break;
        }
        rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    }
    return length != 0;
}

// What of the process `pid`, whose folder is `dir` (PROC/PID), holds the drive. Its main thread
// first; nothing more when that is denied (nothing of the process can be seen then). Then each
// other thread (PROC/PID/task/TID): its folders, which it may have of its own; its descriptors
// when the kernel does not say its table is the main thread's (kcmp); and its program and maps
// when the main thread's maps were empty, since a main thread that has ended has neither.
Look look_at(const std::string& dir, pid_t pid, const Drive& drive) {
    Look look;
    look_at_link(dir, "/cwd", kHoldFolder, drive, look);
    if (look.denied) {
        return look;
    }
    look_at_link(dir, "/root", kHoldRoot, drive, look);
    look_at_link(dir, "/exe", kHoldProgram, drive, look);
    look_at_files(dir + "/fd", drive, look);
    bool mapped = look_at_maps(dir + "/maps", drive.devices, look);
    drive.goes_on();
    const std::unique_ptr<DIR, int (*)(DIR*)> tasks(::opendir((dir + "/task").c_str()),
                                                    &::closedir);
    while (const dirent* entry = tasks ? ::readdir(tasks.get()) : nullptr) {
        const std::optional<pid_t> thread = number_of<pid_t>(entry->d_name, 10);
        if (!thread || *thread == pid) {
            continue;
        }
        const std::string task = dir + "/task/" + entry->d_name;
        look_at_link(task, "/cwd", kHoldFolder, drive, look);
        look_at_link(task, "/root", kHoldRoot, drive, look);
        if (::syscall(SYS_kcmp, pid, *thread, KCMP_FILES, 0, 0) != 0) {
            look_at_files(task + "/fd", drive, look);
        }
        if (!mapped) {
            look_at_link(task, "/exe", kHoldProgram, drive, look);
            mapped = look_at_maps(task + "/maps", drive.devices, look);
            drive.goes_on();
        }
    }
    return look;
}

} // namespace

std::optional<ProcStat> parse_proc_stat(std::string_view text) {
    const std::size_t open = text.find('(');
    const std::size_t close = text.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open ||
        text.substr(close + 1, 1) != " ") {
        return std::nullopt;
    }
    // The fields after the comm, from field 3 (the state); field 22 is the 20th of them.
    std::string_view rest = text.substr(close + 2);
    std::string_view field;
    for (int index = 3; index <= 22; ++index) {
        const std::size_t end = rest.find(' ');
        field = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
        if (field.empty()) {
            return std::nullopt;
        }
    }
    const std::optional<std::uint64_t> start = number_of<std::uint64_t>(field, 10);
    if (!start) {
        return std::nullopt;
    }
    return ProcStat{std::string(text.substr(open + 1, close - open - 1)), *start};
}

std::optional<ProcStat> read_proc_stat(const std::string& proc_root, pid_t pid) {
    const std::string path = proc_root + "/" + std::to_string(pid) + "/stat";
    g_autofree char* text = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &text, &length, nullptr)) {
        return std::nullopt;
    }
    return parse_proc_stat({text, length});
}

std::optional<dev_t> maps_line_device(std::string_view line) {
    // START-END PERMS OFFSET MAJ:MIN INODE PATH: the fourth field, after three single spaces.
    std::size_t start = 0;
    for (int field = 0; field < 3; ++field) {
        start = line.find(' ', start);
        if (start == std::string_view::npos) {
            return std::nullopt;
        }
        ++start;
    }
    const std::size_t end = line.find(' ', start);
    const std::string_view device = line.substr(start, end - start);
    const std::size_t colon = device.find(':');
    if (colon == std::string_view::npos || end == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view inode = line.substr(end + 1, line.find(' ', end + 1) - end - 1);
    const auto major_number = number_of<unsigned int>(device.substr(0, colon), 16);
    const auto minor_number = number_of<unsigned int>(device.substr(colon + 1), 16);
    const auto inode_number = number_of<std::uint64_t>(inode, 10);
    if (!major_number || !minor_number || !inode_number || *inode_number == 0) {
        return std::nullopt;
    }
    return makedev(*major_number, *minor_number);
}

Result<DriveUsers> find_drive_users(dev_t device, uid_t uid, const std::string& proc_root) {
    return find_drive_users(std::vector<dev_t>{device}, uid, proc_root);
}

Result<DriveScan> start_drive_scan(const std::vector<dev_t>& devices, uid_t uid,
                                   const std::string& proc_root) {
    const std::string failed_words = "Could not look at the running programs: ";
    if (std::find(devices.begin(), devices.end(), dev_t{0}) != devices.end()) {
        return Result<DriveScan>::err({failed_words + kNoDeviceReason});
    }
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(proc_root.c_str()), &::closedir);
    if (!dir) {
        return Result<DriveScan>::err({failed_words + g_strerror(errno)});
    }
    DriveScan scan;
    while (const dirent* entry = ::readdir(dir.get())) {
        const std::optional<pid_t> pid = number_of<pid_t>(entry->d_name, 10);
        if (pid && *pid != ::getpid()) {
            scan.pids.push_back(*pid);
        }
    }
    // A kernel that cannot list its sockets leaves only them unseen: the rest is still found.
    const auto sockets =
        std::make_shared<std::vector<std::uint64_t>>(bound_sockets(devices).value_or({}));
    scan.look = [devices, sockets, uid, proc_root](pid_t pid, const DriveScan::GoesOn& goes_on) {
        DriveUsers found;
        const std::string folder = proc_root + "/" + std::to_string(pid);
        struct stat owner {};
        if (::stat(folder.c_str(), &owner) != 0) {
            return found;
        }
        // Read first: a process that takes the pid after this read has another start time.
        std::optional<ProcStat> stat_line = read_proc_stat(proc_root, pid);
        if (!stat_line) {
            return found; // it has ended
        }
        const Look look = look_at(folder, pid, Drive{devices, *sockets, goes_on});
        if (owner.st_uid != uid) {
            found.others = look.holds != 0 ? 1 : 0;
        } else if (look.holds != 0) {
            found.users.push_back(
                {pid, std::move(stat_line->comm), stat_line->start_time, look.holds});
        } else if (look.denied) {
            found.hidden = 1;
        }
        return found;
    };
    return Result<DriveScan>::ok(std::move(scan));
}

Result<DriveUsers> find_drive_users(const std::vector<dev_t>& devices, uid_t uid,
                                    const std::string& proc_root) {
    const Result<DriveScan> scan = start_drive_scan(devices, uid, proc_root);
    if (!scan) {
        return Result<DriveUsers>::err(scan.error());
    }
    DriveUsers found;
    for (const pid_t pid : scan.value().pids) {
        const DriveUsers one = scan.value().look(pid, [] {});
        found.users.insert(found.users.end(), one.users.begin(), one.users.end());
        found.others += one.others;
        found.hidden += one.hidden;
    }
    return Result<DriveUsers>::ok(std::move(found));
}

} // namespace vermilion
