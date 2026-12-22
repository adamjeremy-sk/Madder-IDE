// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The process of an IDE as all its locks know it: what it last said to the guard, which alone
// decides whether a lock may end it while it holds an open project's drive.

#pragma once

#include <sys/types.h>

#include <atomic>
#include <cstdint>

#include "project/guard_protocol.h"

namespace vermilion {

// One for each process, shared by its registrations and by every lock of its projects, also one
// started again or one that outlives the registration: so nothing an IDE has said is lost with a
// lock or a registration (R4-3). The service tells it what the IDE did, on the main loop; the
// locks' workers ask it at the moment they would end the IDE. Not copyable.
class IdeProcess {
public:
    // The process `pid`, through a copy of its `pidfd` (-1: none, and it can only be ended as a
    // program that a scan sees). It has just spoken: it is spared. One that leaves with a project
    // open has `left_ms` to let go of its drive.
    IdeProcess(pid_t pid, int pidfd, int left_ms);
    IdeProcess(const IdeProcess&) = delete;
    IdeProcess& operator=(const IdeProcess&) = delete;

    pid_t pid() const { return pid_; }
    int pidfd() const { return pidfd_.get(); }
    // Whether it still runs, so that no other process can have its pid; false without a pidfd.
    bool is_running() const;

    void spoke();  // it answered LockNow, in time or late, or registered (again)
    void silent(); // LockNow's time ran out without its answer
    void left();   // it unregistered with a project open: it was asked nothing

    // Whether a lock may end it now: it did not answer, or it left longer than `left_ms` ago.
    bool may_be_ended() const;

private:
    pid_t pid_;
    GuardFd pidfd_;
    std::int64_t left_ms_;
    // When it may be ended, monotonic microseconds: kNever once it spoke, 0 while it is silent.
    std::atomic<std::int64_t> from_us_;
};

} // namespace vermilion
