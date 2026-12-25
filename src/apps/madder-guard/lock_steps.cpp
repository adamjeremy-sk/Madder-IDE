// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The blocking steps of a lock: the container found again, its holders ended, its drive unmounted
// and locked, and the words for a lock that waits.

#include "apps/madder-guard/lock_steps.h"

#include <glib.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

#include <algorithm>
#include <functional>

#include "apps/madder-guard/container_check.h"
#include "apps/madder-guard/login_sweep.h"
#include "project/container_checks.h"
#include "project/container_name.h"
#include "project/container_session.h"
#include "project/guard_settings.h"

namespace madder {
namespace {

// How long a loop that goes by itself after Lock is waited for, and how often it is looked at.
constexpr int kLoopGoneMs = 3000;
constexpr int kLoopLookMs = 100;

constexpr const char* kLockFailed = "Could not lock the encrypted project: ";

std::string names(const std::vector<std::string>& programs) {
    std::string text;
    for (std::size_t i = 0; i < programs.size() && i < 3; ++i) {
        text += (i == 0 ? "" : ", ") + programs[i];
    }
    return text + (programs.size() > 3 ? ", ..." : "");
}

// `value` added to `values` unless it is empty (a device 0, an empty UUID) or there already.
template <typename T>
void add_once(std::vector<T>& values, const T& value) {
    if (value != T{} && std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

// The inner mounts the drive's lazy unmount does not undo: loops inside it (undone again) and the
// Foreign mounts the mount table still has.
std::vector<InnerMount> still_inside(const UdisksClient& udisks, const LockTools& tools,
                                     const std::vector<InnerMount>& inner) {
    std::vector<InnerMount> loops;
    std::vector<InnerMount> left;
    const Result<std::vector<vermilion::MountEntry>> table = tools.read_mounts();
    for (const InnerMount& mount : inner) {
        if (mount.kind == InnerKind::Loop) {
            loops.push_back(mount);
        } else if (mount.kind == InnerKind::Foreign) {
            const std::optional<vermilion::MountEntry> entry =
                table ? vermilion::mount_at(table.value(), mount.mount_point) : std::nullopt;
            if (!table || (entry && makedev(entry->dev_major, entry->dev_minor) == mount.device)) {
                left.push_back(mount);
            }
        }
    }
    for (const InnerMount& mount : undo_inner_mounts(udisks, tools.fuse_unmount, loops)) {
        left.push_back(mount);
    }
    return left;
}

// Whether `ide` is there, may be ended by now, and can be: through its pidfd.
bool can_end(const std::shared_ptr<IdeProcess>& ide) {
    return ide && ide->pidfd() >= 0 && ide->may_be_ended();
}

} // namespace

bool is_hurried(const LockRequest& request) {
    return request.reason == LockReason::Sleep || request.reason == LockReason::Shutdown ||
           (request.hurried && *request.hurried);
}

int end_grace_ms(LockReason reason) {
    return reason == LockReason::Sleep || reason == LockReason::Shutdown ? kSleepEndGraceMs
                                                                         : kEndGraceMs;
}

LockTools real_lock_tools(uid_t uid) {
    LockTools tools;
    const auto finder = std::make_shared<DriveFinder>([uid](const std::vector<dev_t>& devices) {
        Result<DriveScan> scan = start_drive_scan(devices, uid);
        if (scan) { // the newest first: more likely the person's own programs
            std::sort(scan.value().pids.begin(), scan.value().pids.end(), std::greater<>());
        }
        return scan;
    });
    tools.find_users = [finder](const std::vector<dev_t>& devices, bool hurried) {
        return finder->find(devices, hurried);
    };
    tools.end_users = end_programs;
    tools.end_ide = end_by_pidfd;
    tools.read_mounts = mount_table_now;
    tools.fuse_unmount = run_fusermount;
    tools.find_unlocked = find_unlocked_containers;
    tools.check_container = [](const GuardContainer& container, const UdisksClient& udisks,
                               uid_t uid) {
        return check_container_with_udisks(container, udisks, uid);
    };
    tools.opening_number = opening_number_of;
    tools.clean = clean_traces;
    return tools;
}

Result<std::vector<vermilion::MountEntry>> mount_table_now() {
    const Result<std::string> text = read_mount_table();
    if (!text) {
        return Result<std::vector<vermilion::MountEntry>>::err(text.error());
    }
    return vermilion::parse_mount_table(text.value());
}

UdisksResult<DriveNow> find_drive_now(const UdisksClient& udisks, const GuardContainer& container,
                                      const OpeningNumber& number) {
    DriveNow now;
    const UdisksResult<bool> open = is_still_open(udisks, container, number);
    if (!open) {
        return open.error();
    }
    if (!open.value()) {
        return now;
    }
    now.loop = container.loop; // whatever its file is called now, and whoever attached it
    now.cleartext = container.cleartext;
    const UdisksResult<std::string> luks = udisks.id_uuid(now.loop);
    add_once(now.fs_uuids, luks ? container_fs_uuid(luks.value()) : std::string());
    const UdisksResult<std::vector<std::string>> points = udisks.mount_points(now.cleartext);
    const UdisksResult<dev_t> device = udisks.device_number(now.cleartext);
    if (!points || !device) {
        return points ? device.error() : points.error();
    }
    now.mount_points = points.value();
    now.device = device.value();
    const UdisksResult<std::string> uuid = udisks.id_uuid(now.cleartext);
    add_once(now.fs_uuids, uuid ? uuid.value() : std::string());
    add_once(now.fs_uuids, container.fs_uuid);
    return now;
}

Holders end_holders(const LockTools& tools, const std::vector<dev_t>& devices,
                    const SessionCore& core, const IdeProcess* ide, int grace_ms, int rounds,
                    const std::atomic<bool>* hurried, const DriveTurn* turn, bool unmount_next) {
    Holders holders;
    for (int round = 0;; ++round) {
        const bool hurry = hurried != nullptr && *hurried; // sleep came meanwhile (R2-6)
        const Result<DriveUsers> found =
            tools.find_users(devices, hurry || grace_ms <= kSleepEndGraceMs);
        holders.core.clear();
        holders.left.clear();
        if (!found) {
            holders.looked = false;
            return holders;
        }
        holders.complete = found.value().complete;
        holders.others = found.value().others;
        holders.hidden = found.value().hidden;
        std::vector<DriveUser> to_end;
        for (const DriveUser& user : found.value().users) {
            if (is_session_core(user, core)) {
                holders.core.push_back(user.comm);
            } else if (ide != nullptr && user.pid == ide->pid() && !ide->may_be_ended()) {
                holders.left.push_back(user.comm);
            } else {
                to_end.push_back(user);
            }
        }
        if (to_end.empty() || (turn != nullptr && turn->is_given_up()) ||
            round >= (hurry ? std::min(rounds, 1) : rounds)) {
            for (const DriveUser& user : to_end) {
                holders.left.push_back(user.comm);
            }
            return holders;
        }
        const EndReport report =
            tools.end_users(to_end, hurry ? std::min(grace_ms, kSleepEndGraceMs) : grace_ms);
        holders.ended.insert(holders.ended.end(), report.ended.begin(), report.ended.end());
        if (unmount_next && (hurry || grace_ms <= kSleepEndGraceMs)) {
            holders.complete = false;
            return holders;
        }
    }
}

LockStart start_lock(const LockRequest& request, const UdisksClient& udisks, const LockTools& tools,
                     int rounds) {
    // logind waits about 5 s at sleep and shutdown: one round, no wait for the IDE's end; the same
    // from the moment a lock that runs is hurried.
    const std::atomic<bool>* hurried = request.hurried.get();
    rounds = is_hurried(request) ? std::min(rounds, 1) : rounds;
    LockStart start;
    const UdisksResult<DriveNow> drive =
        find_drive_now(udisks, request.container, tools.opening_number);
    if (!drive) {
        start.failure = drive.error();
        return start;
    }
    start.drive = drive.value();
    const DriveNow& now = start.drive;
    if (request.crash) {
        // udisks lists every mount of the drive by path: the note goes to the one it made.
        const bool registered = std::find(now.mount_points.begin(), now.mount_points.end(),
                                          request.container.mount) != now.mount_points.end();
        const Status written =
            now.mount_points.empty()
                ? Status::err({"the encrypted project is not mounted"})
                : write_crash_note(registered ? request.container.mount : now.mount_points.front(),
                                   crash_note_name(request.crash->ended_us),
                                   crash_note_text(*request.crash), now.device);
        start.note_error = written ? "" : written.error().message;
    }
    const int grace = end_grace_ms(request.reason);
    const IdeProcess* ide = request.ide.get();
    if (now.mount_points.empty()) {
        // Unmounted already (by force, before a guard restart), yet still unlocked: its holders
        // are found by its device's number all the same.
        if (request.turn && !request.turn->take()) {
            return start;
        }
        if (!now.cleartext.empty() && now.device != 0) {
            add_once(start.devices, now.device);
            start.holders = end_holders(tools, start.devices, request.core, ide, grace, rounds,
                                        hurried, request.turn.get());
        }
        return start;
    }
    const Result<std::vector<vermilion::MountEntry>> table = tools.read_mounts();
    const UdisksResult<std::vector<InnerMount>> inner =
        table ? find_inner_mounts(udisks, table.value(), now.mount_points, now.device, request.uid)
              : UdisksResult<std::vector<InnerMount>>(std::vector<InnerMount>());
    add_once(start.devices, now.device);
    for (const InnerMount& mount : inner ? inner.value() : std::vector<InnerMount>()) {
        add_once(start.devices, mount.device);
    }
    start.holders = end_holders(tools, start.devices, request.core, ide, grace, rounds, hurried,
                                request.turn.get(), true);
    if (request.turn && !request.turn->take()) {
        return start; // an IDE has opened the project meanwhile
    }
    const UdisksResult<bool> open = is_still_open(udisks, request.container, tools.opening_number);
    if (open && !open.value()) { // the endings took a while: it was locked meanwhile
        start.drive = {};
        return start;
    }
    start.inner_left = inner ? undo_inner_mounts(udisks, tools.fuse_unmount, inner.value())
                             : std::vector<InnerMount>();
    UdisksStatus unmounted = udisks.unmount(now.cleartext);
    if (!unmounted && unmounted.error().failure == UdisksFailure::Busy && can_end(request.ide) &&
        !is_hurried(request)) {
        tools.end_ide(ide->pidfd(), grace);
        start.ide_ended = true;
        start.holders = end_holders(tools, start.devices, request.core, ide, grace, rounds, hurried,
                                    request.turn.get());
        start.inner_left = undo_inner_mounts(udisks, tools.fuse_unmount, start.inner_left);
        unmounted = udisks.unmount(now.cleartext);
    }
    if (!unmounted && unmounted.error().failure == UdisksFailure::Busy) {
        unmounted = udisks.force_unmount(now.cleartext);
        start.forced = unmounted.is_ok();
        if (start.forced && !start.ide_ended && can_end(request.ide)) {
            // Hurried, or silent only since: only now that nothing new can enter.
            tools.end_ide(ide->pidfd(), kSleepEndGraceMs);
            start.ide_ended = true;
        }
    }
    if (!unmounted) {
        start.failure = unmounted.error();
    }
    return start;
}

LookAgain look_again(const LockRequest& request, const UdisksClient& udisks, const LockTools& tools,
                     const std::vector<dev_t>& devices, const std::vector<InnerMount>& inner_left,
                     bool held) {
    const int grace = is_hurried(request) ? kSleepEndGraceMs : end_grace_ms(request.reason);
    LookAgain look;
    const UdisksResult<bool> open = is_still_open(udisks, request.container, tools.opening_number);
    if (open && !open.value()) {
        look.gone = true;
        return look;
    }
    // Mounted again while the lock pends (one click in the file manager, the IDE): unmounted again.
    const UdisksResult<std::vector<std::string>> points =
        open ? udisks.mount_points(request.container.cleartext)
             : UdisksResult<std::vector<std::string>>(open.error());
    if (points && !points.value().empty()) {
        look.remounted = udisks.force_unmount(request.container.cleartext).is_ok();
    }
    look.holders = end_holders(tools, devices, request.core, request.ide.get(), grace, 1);
    if (look.holders.ended.empty() && held && can_end(request.ide)) {
        tools.end_ide(request.ide->pidfd(), grace);
        look.ide_ended = true;
    }
    look.inner_left = still_inside(udisks, tools, inner_left);
    return look;
}

LockAttempt lock_drive(const UdisksClient& udisks, const GuardContainer& container,
                       const DriveNow& drive, const OpeningNumber& number) {
    using Kind = LockAttempt::Kind;
    const UdisksResult<bool> there =
        drive.loop.empty() ? UdisksResult<bool>(false) : is_still_open(udisks, container, number);
    if (!there) { // udisks could not be asked: never taken as locked, asked again
        return {Kind::Busy, kLockFailed + there.error().reason, false};
    }
    if (!there.value()) {
        return {Kind::Locked, "", false, true}; // it was locked meanwhile
    }
    // The loop has a number of its own as well: once locked, it may go by itself (Autoclear) and
    // its name to another opening at once, whose loop is not to be detached.
    const std::uint64_t attached = number(udisks, drive.loop);
    const auto is_anothers = [&] {
        const std::uint64_t now = attached != 0 ? number(udisks, drive.loop) : 0;
        return now != 0 && now != attached;
    };
    const UdisksStatus locked = udisks.lock(drive.loop);
    if (!locked) {
        const bool busy = locked.error().failure == UdisksFailure::Busy;
        return {busy ? Kind::Busy : Kind::Failed, kLockFailed + locked.error().reason, busy};
    }
    if (is_anothers()) {
        return {Kind::Locked, "", false};
    }
    const UdisksStatus detached = udisks.delete_loop(drive.loop);
    if (detached || detached.error().failure != UdisksFailure::NotAuthorized) {
        return {Kind::Locked, "", false};
    }
    // udisks refuses to detach a loop that goes by itself until it has gone.
    for (int waited = 0; waited <= kLoopGoneMs; waited += kLoopLookMs) {
        const UdisksResult<std::string> now = udisks.backing_file(drive.loop);
        if ((now && now.value().empty()) || is_anothers()) {
            return {Kind::Locked, "", false};
        }
        g_usleep(kLoopLookMs * 1000);
    }
    return {Kind::Locked, kStillAttachedReason, false};
}

unsigned held_by(const Holders& holders, const std::vector<InnerMount>& inner_left) {
    unsigned causes = 0;
    causes |= holders.core.empty() ? 0u : kHeldByCore;
    causes |= holders.left.empty() ? 0u : kHeldByStubborn;
    causes |= holders.others > 0 ? kHeldByOtherAccount : 0u;
    causes |= inner_left.empty() ? 0u : kHeldByInnerMount;
    causes |= holders.looked ? 0u : kHeldUnseen;
    causes |= holders.complete ? 0u : kStillLooking;
    return causes;
}

std::string pending_message(unsigned causes, const Holders& holders) {
    if ((causes & kHeldSilent) != 0) {
        return "The encrypted project is not locked yet: the encrypted project's drive does not "
               "answer. Madder keeps trying.";
    }
    std::string who;
    if ((causes & kHeldByCore) != 0) {
        who = "Part of your desktop session (" + names(holders.core) + ") is still using it.";
    } else if ((causes & kHeldByStubborn) != 0) {
        who = "A program that did not quit (" + names(holders.left) + ") is still using it.";
    } else if ((causes & kHeldByOtherAccount) != 0) {
        who = "A program of another account is still using it.";
    } else if ((causes & kHeldByInnerMount) != 0) {
        who = "Something mounted inside it could not be unmounted.";
    } else if ((causes & kStillLooking) != 0) {
        who = "Madder is still looking for the program that uses it.";
    } else {
        who = "A program Madder cannot see is still using it.";
    }
    return guard_text("The encrypted project is not locked yet. " + who +
                      " Nothing new can reach its files, and it locks as soon as that lets go.");
}

} // namespace madder
