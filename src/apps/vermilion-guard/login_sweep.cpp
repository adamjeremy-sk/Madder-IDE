// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The login check: the unlocked containers found through udisks, those no IDE claims handed on,
// and the listed projects' traces cleaned.

#include "apps/vermilion-guard/login_sweep.h"

#include <glib.h>

#include <algorithm>
#include <map>
#include <utility>

#include "apps/vermilion-guard/trace_prefixes.h"
#include "apps/vermilion-guard/worker_task.h"
#include "core/recovery_store.h"
#include "core/settings_file.h"
#include "project/container_name.h"

namespace vermilion {

namespace {

constexpr std::string_view kDeleted = " (deleted)";

// Whether one of `points` is a place where udisks mounts the drives of this process' user.
bool is_mounted_for_us(const std::vector<std::string>& points, const std::string& digits) {
    const std::vector<std::string> ours = drive_mount_points(g_get_user_name(), digits);
    return std::any_of(points.begin(), points.end(), [&](const std::string& point) {
        return std::any_of(ours.begin(), ours.end(), [&](const std::string& our) {
            return point.compare(0, our.size(), our) == 0;
        });
    });
}

} // namespace

struct LoginSweep::Job {
    UdisksClient udisks;
    std::shared_ptr<const SystemdUser> systemd;
    uid_t uid = 0;
    std::string user;
    LockTools tools;
    std::vector<TraceFolders> folders;
    std::vector<std::string> skip;
};

bool has_gone(const UdisksClient& udisks, const std::string& cleartext) {
    const UdisksResult<bool> listed = udisks.lists(cleartext);
    return listed && !listed.value();
}

namespace {

// `loop`, unlocked as `cleartext`, as a container of Vermilion's, or nothing: known by the pair of
// its UUIDs, which no rename changes, or by its file's name when the person attached it (`own`).
UdisksResult<std::optional<GuardContainer>> unlocked_container(const UdisksClient& udisks,
                                                               const UdisksLoop& loop,
                                                               const std::string& cleartext,
                                                               bool own) {
    const std::optional<GuardContainer> none;
    const UdisksResult<std::vector<std::string>> points = udisks.mount_points(cleartext);
    if (!points) {
        return points.error();
    }
    const UdisksResult<std::string> luks = udisks.container_uuid(loop.object, cleartext);
    const UdisksResult<std::string> uuid = luks ? udisks.id_uuid(cleartext) : luks;
    if (!uuid) {
        if (has_gone(udisks, cleartext)) {
            return none; // locked just now
        }
        return uuid.error(); // is_claimed() needs it
    }
    std::string file = loop.backing_file;
    const bool deleted =
        file.size() > kDeleted.size() &&
        file.compare(file.size() - kDeleted.size(), kDeleted.size(), kDeleted) == 0;
    if (deleted) {
        file.resize(file.size() - kDeleted.size());
    }
    const std::string name = file.substr(file.rfind('/') + 1);
    std::string digits = container_digits(luks.value());
    if (digits.empty() && own && is_container_file_name(name)) {
        digits = name.substr(0, kContainerDigits);
    }
    if (digits.empty() || (!own && !is_mounted_for_us(points.value(), digits))) {
        return none; // no container of Vermilion's, or perhaps another person's
    }
    GuardContainer container;
    container.file = file; // device and inode 0: the file is not looked at
    container.loop = loop.object;
    container.cleartext = container.filesystem = cleartext;
    container.mount = points.value().empty() ? "" : points.value().front();
    container.digits = digits;
    container.fs_uuid = uuid.value();
    return std::optional<GuardContainer>(std::move(container));
}

} // namespace

UdisksResult<std::vector<GuardContainer>> find_unlocked_containers(const UdisksClient& udisks,
                                                                   uid_t uid) {
    UdisksResult<std::vector<UdisksLoop>> loops = udisks.loops_of_user(uid);
    // udisks forgets who attached a loop once its file was renamed, and gives root then.
    const UdisksResult<std::vector<UdisksLoop>> roots =
        uid != 0 ? udisks.loops_of_user(0)
                 : UdisksResult<std::vector<UdisksLoop>>(std::vector<UdisksLoop>());
    if (!loops || !roots) {
        return loops ? roots.error() : loops.error();
    }
    // One read for all: a system has a loop of root's for each snap (R5-3).
    const UdisksResult<std::map<std::string, std::string>> cleartexts = udisks.cleartexts();
    if (!cleartexts) {
        return cleartexts.error();
    }
    const std::size_t own = loops.value().size();
    loops.value().insert(loops.value().end(), roots.value().begin(), roots.value().end());
    std::vector<GuardContainer> found;
    for (std::size_t i = 0; i < loops.value().size(); ++i) {
        const UdisksLoop& loop = loops.value()[i];
        const auto cleartext = cleartexts.value().find(loop.object);
        if (cleartext == cleartexts.value().end()) {
            continue; // locked, or never encrypted
        }
        const UdisksResult<std::optional<GuardContainer>> container =
            unlocked_container(udisks, loop, cleartext->second, i < own);
        if (!container) {
            return container.error();
        }
        if (container.value()) {
            found.push_back(*container.value());
        }
    }
    return found;
}

std::vector<KnownProject> listed_encrypted_projects(const std::string& state_dir) {
    g_autofree char* path =
        g_build_filename(state_dir.c_str(), "vermilion", "state.ini", static_cast<char*>(nullptr));
    SettingsFile state(path);
    state.load();
    const ProjectList list = load_projects(state, recovery_program_name(RecoveryProgram::Ide));
    std::vector<KnownProject> encrypted;
    for (const KnownProject& project : list.entries()) {
        if (project.encrypted()) {
            encrypted.push_back(project);
        }
    }
    return encrypted;
}

TraceWork listed_trace_work(const TraceFolders& folders, const std::string& user,
                            const std::vector<KnownProject>& projects,
                            const std::vector<std::string>& skip) {
    TraceWork work{folders, {}, {}};
    for (const KnownProject& project : projects) {
        const std::string digits = container_digits(project.uuid);
        if (digits.empty() || std::find(skip.begin(), skip.end(), digits) != skip.end()) {
            continue;
        }
        for (const std::string& point : drive_mount_points(user, digits)) {
            work.prefixes.push_back(drive_uri_prefix(point));
        }
        work.fs_uuids.push_back(container_fs_uuid(project.uuid));
    }
    return work;
}

LoginSweep::LoginSweep(UdisksClient udisks, std::shared_ptr<const SystemdUser> systemd, uid_t uid,
                       std::string user, LockTools tools)
    : job_(std::make_shared<Job>(Job{
          std::move(udisks), std::move(systemd), uid, std::move(user), std::move(tools), {}, {}})) {
}

void LoginSweep::start(std::vector<TraceFolders> folders, std::vector<std::string> skip,
                       Claimed claimed, Found found, Cleaned cleaned) {
    job_->folders = std::move(folders);
    job_->skip = std::move(skip);
    const std::shared_ptr<Job> job = job_;
    const auto containers =
        std::make_shared<UdisksResult<std::vector<GuardContainer>>>(std::vector<GuardContainer>());
    const std::weak_ptr<char> alive = alive_;
    run_on_lock_worker(
        [job, containers] {
            *containers = job->tools.find_unlocked(job->udisks, job->uid);
            for (std::size_t i = 0; *containers && i < containers->value().size(); ++i) {
                GuardContainer& each = containers->value()[i];
                each.opening = job->tools.opening_number(job->udisks, each.cleartext);
            }
        },
        [job, alive, containers, claimed = std::move(claimed), found = std::move(found),
         cleaned = std::move(cleaned)] {
            if (!alive.lock()) {
                return;
            }
            // The cleaning, a job of its own: a thumbnail on a mount that does not answer can hold
            // it, never the check (R2-2).
            const auto traces = std::make_shared<LoginSweepReport>();
            if (!job->folders.empty()) {
                run_on_lock_worker(
                    [job, traces] {
                        for (const TraceFolders& each : job->folders) {
                            const TraceReport report = job->tools.clean(
                                listed_trace_work(each, job->user,
                                                  listed_encrypted_projects(each.state_dir),
                                                  job->skip),
                                job->systemd.get(), kGvfsStopWaitMs);
                            traces->traces_removed += report.removed;
                            traces->trace_message =
                                report.message.empty() ? traces->trace_message : report.message;
                        }
                    },
                    [traces, cleaned] { cleaned(*traces); });
            }
            LoginSweepReport report;
            if (*containers) {
                for (const GuardContainer& each : containers->value()) {
                    if (!claimed(each)) {
                        report.unclaimed.push_back(each);
                    }
                }
            } else {
                report.error = containers->error().reason;
            }
            found(report); // last: it may destroy the sweep
        });
}

} // namespace vermilion
