// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The traces cleaned in one pass: gvfs's metadata daemon stopped and waited for, then the three
// cleaners of step 3.

#include "apps/vermilion-guard/trace_cleaning.h"

#include <glib.h>

#include <string_view>

#include "apps/vermilion-guard/gvfs_metadata_clean.h"
#include "apps/vermilion-guard/recent_clean.h"
#include "apps/vermilion-guard/thumbnail_clean.h"
#include "project/systemd_user.h"

namespace vermilion {
namespace {

// How often the daemon's state is asked while it stops.
constexpr int kStopPollMs = 100;

bool running(std::string_view state) {
    return state == "active" || state == "activating" || state == "reloading";
}

// Stops gvfs's metadata daemon when it runs, and waits at most `wait_ms` until it has stopped.
void stop_gvfs_metadata(const SystemdUser& systemd, int wait_ms) {
    const Result<std::string> state = systemd.active_state(kGvfsMetadataUnit);
    if (!state || (running(state.value()) && !systemd.stop_unit(kGvfsMetadataUnit)) ||
        (!running(state.value()) && state.value() != "deactivating")) {
        return;
    }
    for (int waited = 0; waited < wait_ms; waited += kStopPollMs) {
        const Result<std::string> now = systemd.active_state(kGvfsMetadataUnit);
        if (!now || (!running(now.value()) && now.value() != "deactivating")) {
            return;
        }
        g_usleep(kStopPollMs * 1000);
    }
}

} // namespace

TraceFolders own_trace_folders() {
    return {g_get_user_cache_dir(), g_get_user_data_dir(), g_get_user_state_dir(),
            g_get_user_runtime_dir(), g_get_home_dir()};
}

TraceFolders ide_trace_folders(const GuardIde& ide, const TraceFolders& own) {
    return {ide.cache_dir, ide.data_dir, ide.state_dir, own.runtime_dir, own.home_dir};
}

TraceReport clean_traces(const TraceWork& work, const SystemdUser* systemd, int stop_wait_ms) {
    TraceReport report;
    if (!work.fs_uuids.empty() && systemd != nullptr) {
        stop_gvfs_metadata(*systemd, stop_wait_ms);
    }
    report.removed +=
        clean_thumbnails(work.folders.cache_dir, work.prefixes, work.folders.home_dir);
    report.removed += clean_app_thumbnails(work.folders.home_dir, work.prefixes);
    for (const std::string& uuid : work.fs_uuids) {
        report.removed +=
            clean_gvfs_metadata(work.folders.data_dir, work.folders.runtime_dir, uuid);
    }
    if (!work.prefixes.empty()) {
        const Result<int> recent =
            clean_recent_files(work.folders.data_dir, work.prefixes, work.folders.home_dir);
        if (recent) {
            report.removed += recent.value();
        } else {
            report.message = kRecentNotCleanedMessage;
        }
    }
    return report;
}

} // namespace vermilion
