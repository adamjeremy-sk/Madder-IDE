// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Whether a drive's user is of the session's core, by its pid or its comm.

#include "apps/vermilion-guard/session_core.h"

#include <algorithm>

namespace vermilion {

bool is_session_core(const DriveUser& user, const SessionCore& core) {
    if (core.user_manager > 0 && user.pid == core.user_manager) {
        return true;
    }
    if (std::find(core.leaders.begin(), core.leaders.end(), user.pid) != core.leaders.end()) {
        return true;
    }
    return std::find(kSessionCoreNames.begin(), kSessionCoreNames.end(), user.comm) !=
           kSessionCoreNames.end();
}

} // namespace vermilion
