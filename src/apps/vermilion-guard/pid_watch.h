// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The end of a process seen through its pidfd in the main loop: a registered IDE's, and the
// leader's of the session it belongs to.

#pragma once

#include <sys/types.h>

#include <functional>
#include <memory>

#include "project/guard_protocol.h"

typedef struct _GSource GSource;

namespace vermilion {

// Watches one process through a pidfd (pidfd_open(), which needs no permission over the process,
// so another account's session leader can be watched too). `ended` comes once, on the main loop of
// the thread that made the watch: when the process has ended, or, when no pidfd could be opened
// (no such process any more), soon after the watch was made, never from inside the constructor.
// It may destroy the watch. The pidfd is kept while the watch lives, and never signalled here.
// Not copyable.
class PidWatch {
public:
    PidWatch(pid_t pid, std::function<void()> ended);
    ~PidWatch();
    PidWatch(const PidWatch&) = delete;
    PidWatch& operator=(const PidWatch&) = delete;

    // The pidfd, or -1 when none could be opened.
    int pidfd() const { return pidfd_.get(); }

private:
    struct Callbacks;

    GuardFd pidfd_;
    GSource* source_ = nullptr;
    std::function<void()> ended_;
};

} // namespace vermilion
