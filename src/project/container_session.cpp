// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The container's session: its steps through udisks, and the lock that undoes them.

#include "project/container_session.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "project/container_name.h"

namespace vermilion {

namespace {

// How long a loop device set to go by itself may take to go after Lock.
constexpr int kLoopGoneMs = 3000;

LockReport failed(const UdisksError& error) {
    return LockReport{false, failure_of(error), error.reason};
}

// Locks what udisks shows of `loop` now, rather than what a step recorded (a call that timed out
// may still have been done): its file system unmounted if it is mounted (a cleartext that holds no
// file system is not, and is locked all the same), its cleartext device locked, then the loop
// detached, but only while its BackingFile is exactly `path`. An empty one means it went by
// itself (Autoclear); another name means it is not this file's to detach (its number taken by
// another file, or this file renamed, which udisks refuses anyway); one that cannot be read
// cannot be told, so it is left, and said.
LockReport lock_loop(const UdisksClient& client, const std::string& loop, const std::string& path) {
    const UdisksResult<std::optional<std::string>> cleartext = client.cleartext_of(loop);
    if (!cleartext) {
        return failed(cleartext.error());
    }
    if (cleartext.value()) {
        const std::string& device = *cleartext.value();
        const UdisksResult<std::vector<std::string>> points = client.mount_points(device);
        if (!points) {
            return failed(points.error());
        }
        if (!points.value().empty()) {
            const UdisksStatus unmounted = client.unmount(device);
            if (!unmounted) {
                return failed(unmounted.error());
            }
        }
        const UdisksStatus locked = client.lock(loop);
        if (!locked) {
            return failed(locked.error());
        }
    }
    const UdisksResult<std::string> backing = client.backing_file(loop);
    if (!backing) {
        return LockReport{true, ContainerFailure::Refused, backing.error().reason};
    }
    if (backing.value().empty()) {
        return LockReport{true, ContainerFailure::Refused, ""}; // it went by itself
    }
    if (backing.value() == path) {
        const UdisksStatus detached = client.delete_loop(loop);
        if (detached) {
            return LockReport{true, ContainerFailure::Refused, ""};
        }
        if (detached.error().failure != UdisksFailure::NotAuthorized) {
            return LockReport{true, ContainerFailure::Refused, detached.error().reason};
        }
    }
    // udisks refuses to detach a loop whose file was renamed, and one going by itself, which
    // takes a moment after Lock (26.10): wait for it to go, at most kLoopGoneMs.
    for (int waited = 0; waited < kLoopGoneMs; waited += 100) {
        g_usleep(100000);
        const UdisksResult<std::string> now = client.backing_file(loop);
        if (now && now.value().empty()) {
            return LockReport{true, ContainerFailure::Refused, ""};
        }
    }
    return LockReport{true, ContainerFailure::Refused, kStillAttachedReason};
}

// Locks each of `loops` of the file `path` as lock_loop() does: the first failure, else the last
// reason given.
LockReport lock_each(const UdisksClient& client, const std::vector<std::string>& loops,
                     const std::string& path) {
    LockReport report{true, ContainerFailure::Refused, ""};
    for (const std::string& loop : loops) {
        LockReport each = lock_loop(client, loop, path);
        if (!each.locked) {
            return each;
        }
        if (!each.reason.empty()) {
            report = each;
        }
    }
    return report;
}

// Locks what a LoopSetup or an Unlock that timed out left of the file `path`, once udisks has
// finished it. udisks runs a Lock of a device only once an Unlock of it has ended (both take the
// device's cleanup lock: 2.10.1, 2.10.91 and 2.11.2), and drops it if its caller has left the bus
// meanwhile; so a Lock of `loop` (empty when LoopSetup timed out) is asked first, and its answer
// waited for with no timeout of Vermilion's own, whatever it says (pass 3, R-1). Then every loop
// of the file, found by its BackingFile, and `loop`, are locked and detached.
LockReport lock_late(const UdisksClient& client, const std::string& loop, const std::string& path) {
    if (!loop.empty()) {
        client.with_timeout(kUdisksNoTimeout).lock(loop);
    }
    UdisksResult<std::vector<std::string>> loops = client.loops_with_backing_file(path);
    if (!loops) {
        return failed(loops.error());
    }
    std::vector<std::string>& all = loops.value();
    if (!loop.empty() && std::find(all.begin(), all.end(), loop) == all.end()) {
        all.push_back(loop);
    }
    return lock_each(client, all, path);
}

} // namespace

ContainerFailure failure_of(const UdisksError& error) {
    switch (error.failure) {
    case UdisksFailure::WrongPassword:
        return ContainerFailure::WrongKey;
    case UdisksFailure::NotAuthorized:
        return ContainerFailure::NotAuthorized;
    case UdisksFailure::Busy:
        return ContainerFailure::Busy;
    case UdisksFailure::NoUdisks:
        return ContainerFailure::NoUdisks;
    case UdisksFailure::TimedOut:
    case UdisksFailure::Other:
        break;
    }
    return ContainerFailure::Refused;
}

ContainerSession::ContainerSession(const UdisksClient& client, ContainerFile file)
    : client_(client.with_timeout(client.timeout_ms())), path_(file.path()) {
    file_.emplace(std::move(file));
}

ContainerSession::ContainerSession(ContainerSession&& other) noexcept
    : client_(std::move(other.client_)), file_(std::move(other.file_)),
      lease_(std::move(other.lease_)), path_(std::move(other.path_)), loop_(std::move(other.loop_)),
      cleartext_(std::move(other.cleartext_)), mount_point_(std::move(other.mount_point_)),
      facts_(std::move(other.facts_)), late_(other.late_), armed_(other.armed_) {
    other.armed_ = false;
    other.lease_.reset();
    other.file_.reset();
}

ContainerSession::~ContainerSession() {
    if (armed_) {
        close();
    }
}

Status ContainerSession::hold_lease() {
    Result<FileLease> taken = FileLease::take(fd());
    if (!taken) {
        return Status::err(taken.error());
    }
    lease_.emplace(std::move(taken).value());
    return ok_status();
}

Status ContainerSession::give_name(const std::string& name) {
    const Status named = file_->give_name(name);
    if (named) {
        path_ = file_->path();
    }
    return named;
}

UdisksStatus ContainerSession::attach() {
    const UdisksResult<std::string> loop = client_.loop_setup(fd());
    if (!loop) {
        late_ = loop.error().failure == UdisksFailure::TimedOut;
        return loop.error();
    }
    loop_ = loop.value();
    return Unit{};
}

UdisksStatus ContainerSession::unlock(std::string_view secret) {
    const UdisksResult<std::string> cleartext = client_.unlock(loop_, secret);
    if (!cleartext) {
        late_ = cleartext.error().failure == UdisksFailure::TimedOut;
        return cleartext.error();
    }
    cleartext_ = cleartext.value();
    return client_.set_autoclear(loop_, true);
}

UdisksStatus ContainerSession::mount(const std::string& label) {
    const UdisksStatus labelled = client_.set_label(cleartext_, label);
    if (!labelled) {
        return labelled;
    }
    const UdisksResult<std::string> point = client_.mount(cleartext_);
    if (!point) {
        return point.error();
    }
    mount_point_ = point.value();
    return Unit{};
}

LockReport ContainerSession::close() {
    LockReport report{true, ContainerFailure::Refused, ""};
    if (late_ || !loop_.empty()) {
        report = late_ ? lock_late(client_, loop_, path_) : lock_loop(client_, loop_, path_);
        if (!report.locked) {
            return report;
        }
        late_ = false;
        loop_.clear();
        cleartext_.clear();
        mount_point_.clear();
    }
    lease_.reset();
    file_.reset();
    armed_ = false;
    return report;
}

LockReport lock_container(ContainerSession& session) {
    return session.close();
}

UdisksResult<std::vector<std::string>> loops_of_container(const UdisksClient& client,
                                                          const std::string& file) {
    UdisksResult<std::vector<std::string>> loops = client.loops_with_backing_file(file);
    const std::string name = file.substr(file.rfind('/') + 1);
    if (!loops || !is_container_file_name(name)) {
        return loops;
    }
    const UdisksResult<std::vector<std::string>> unlocked =
        client.unlocked_containers(name.substr(0, kContainerDigits));
    if (!unlocked) {
        return unlocked.error();
    }
    std::vector<std::string>& all = loops.value();
    for (const std::string& loop : unlocked.value()) {
        if (std::find(all.begin(), all.end(), loop) == all.end()) {
            all.push_back(loop);
        }
    }
    return loops;
}

LockReport lock_outside(const UdisksClient& client, const std::string& path) {
    g_autofree char* folder = g_path_get_dirname(path.c_str());
    g_autofree char* name = g_path_get_basename(path.c_str());
    char* real = ::realpath(folder, nullptr);
    const std::string file = std::string(real != nullptr ? real : folder) + "/" + name;
    std::free(real);
    const UdisksResult<std::vector<std::string>> loops = loops_of_container(client, file);
    if (!loops) {
        return failed(loops.error());
    }
    return lock_each(client, loops.value(), file);
}

} // namespace vermilion
