// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What an IDE's process last said to the guard, kept for all its locks.

#include "apps/vermilion-guard/ide_process.h"

#include <fcntl.h>
#include <glib.h>
#include <poll.h>

#include <limits>

namespace vermilion {

namespace {

constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

} // namespace

IdeProcess::IdeProcess(pid_t pid, int pidfd, int left_ms)
    : pid_(pid), pidfd_(pidfd >= 0 ? ::fcntl(pidfd, F_DUPFD_CLOEXEC, 0) : -1), left_ms_(left_ms),
      from_us_(kNever) {}

bool IdeProcess::is_running() const {
    pollfd ended{pidfd_.get(), POLLIN, 0}; // a pidfd is readable once its process has ended
    return pidfd_.get() >= 0 && ::poll(&ended, 1, 0) == 0;
}

void IdeProcess::spoke() {
    from_us_ = kNever;
}

void IdeProcess::silent() {
    from_us_ = 0;
}

void IdeProcess::left() {
    from_us_ = g_get_monotonic_time() + left_ms_ * 1000;
}

bool IdeProcess::may_be_ended() const {
    return g_get_monotonic_time() >= from_us_;
}

} // namespace vermilion
