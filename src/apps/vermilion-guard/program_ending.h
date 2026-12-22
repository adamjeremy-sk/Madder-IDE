// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Programs that hold the drive ended before a lock: asked to quit, then forced, each through a
// pidfd, so a signal can never reach another process that took its pid.

#pragma once

#include <sys/types.h>

#include <string>
#include <vector>

#include "apps/vermilion-guard/drive_users.h"

namespace vermilion {

// How long the kernel is given to end the programs that SIGKILL was sent to.
inline constexpr int kKernelGraceMs = 1000;

// A program by its pid and its comm, as the IDE names it.
struct ProgramName {
    pid_t pid = 0;
    std::string comm;
};

// What end_programs() did, each program in the order it was given.
struct EndReport {
    std::vector<ProgramName> ended;     // gone: by SIGTERM, by SIGKILL, or before any signal
    std::vector<ProgramName> not_ended; // still running, or not one this process may signal
};

// Ends exactly the programs of `to_end` (the caller has taken out the session's core, the guard
// and the IDE). For each a pidfd is opened, then its start time read again: a pid whose start time
// differs now names another process, or none, so it is never signalled and counts as ended, as
// does a pid with no process. The rest get SIGTERM, then SIGCONT so that a stopped program can
// quit; those still running after `grace_ms` get SIGKILL, and the kernel gets kKernelGraceMs
// more. It returns as soon as all have gone. A pid is never signalled without its pidfd. Blocks
// for at most `grace_ms` plus kKernelGraceMs.
EndReport end_programs(const std::vector<DriveUser>& to_end, int grace_ms);

// Ends the one process `pidfd` is a pidfd of (the IDE's, opened when it registered, so it can
// never name another process): SIGTERM and SIGCONT, SIGKILL when it still runs after `grace_ms`,
// then kKernelGraceMs more. Whether it has ended (also when it had ended before). Blocks for at
// most `grace_ms` plus kKernelGraceMs.
bool end_by_pidfd(int pidfd, int grace_ms);

} // namespace vermilion
