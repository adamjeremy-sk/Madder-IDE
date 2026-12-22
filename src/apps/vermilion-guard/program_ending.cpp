// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The programs ended through pidfds: SIGTERM, a grace, then SIGKILL, poll() telling when each ends.

#include "apps/vermilion-guard/program_ending.h"

#include <poll.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <deque>

namespace vermilion {
namespace {

// Where a program stands.
enum class Standing {
    Running,     // signalled, or about to be
    Gone,        // ended, or its pid names another process or none
    Unreachable, // no pidfd, or this process may not signal it
};

// A program being ended: its pidfd (-1 when none, `error` the errno) and where it stands. The
// pidfd is closed when the target goes.
struct Target {
    explicit Target(pid_t pid)
        : fd(static_cast<int>(::syscall(SYS_pidfd_open, pid, 0))), error(errno) {}
    ~Target() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;

    const int fd;
    const int error;
    Standing standing = Standing::Running;
};

// Sends `signal` through the pidfd of each target still running; one that has gone meanwhile is
// Gone, one this process may not signal is Unreachable.
void signal_all(std::deque<Target>& targets, int signal) {
    for (Target& target : targets) {
        if (target.standing == Standing::Running &&
            ::syscall(SYS_pidfd_send_signal, target.fd, signal, nullptr, 0) != 0) {
            target.standing = errno == ESRCH ? Standing::Gone : Standing::Unreachable;
        }
    }
}

// Whether the process of `pidfd` ends within `ms`: a pidfd becomes readable when it ends.
bool ends_within(int pidfd, int ms) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(ms);
    for (;;) {
        pollfd poll_fd{pidfd, POLLIN, 0};
        const auto left =
            std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()).count();
        const int ready = ::poll(&poll_fd, 1, static_cast<int>(std::max<long long>(left, 0)));
        if (ready > 0) {
            return true;
        }
        if ((ready < 0 && errno != EINTR) || (ready == 0 && Clock::now() >= deadline)) {
            return false;
        }
    }
}

// Waits until every target still running has gone, or `ms` have passed: a pidfd becomes readable
// when its process ends.
void wait_for_ends(std::deque<Target>& targets, int ms) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(ms);
    for (;;) {
        std::vector<pollfd> polls;
        std::vector<Target*> waiting;
        for (Target& target : targets) {
            if (target.standing == Standing::Running) {
                polls.push_back({target.fd, POLLIN, 0});
                waiting.push_back(&target);
            }
        }
        const auto left =
            std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (polls.empty() || left <= 0) {
            return;
        }
        if (::poll(polls.data(), polls.size(), static_cast<int>(left)) < 0 && errno != EINTR) {
            return;
        }
        for (std::size_t i = 0; i < polls.size(); ++i) {
            if (polls[i].revents != 0) {
                waiting[i]->standing = Standing::Gone;
            }
        }
    }
}

} // namespace

bool end_by_pidfd(int pidfd, int grace_ms) {
    if (::syscall(SYS_pidfd_send_signal, pidfd, SIGTERM, nullptr, 0) != 0) {
        return errno == ESRCH;
    }
    ::syscall(SYS_pidfd_send_signal, pidfd, SIGCONT, nullptr, 0);
    if (ends_within(pidfd, grace_ms)) {
        return true;
    }
    ::syscall(SYS_pidfd_send_signal, pidfd, SIGKILL, nullptr, 0);
    return ends_within(pidfd, kKernelGraceMs);
}

EndReport end_programs(const std::vector<DriveUser>& to_end, int grace_ms) {
    std::deque<Target> targets;
    for (const DriveUser& user : to_end) {
        Target& target = targets.emplace_back(user.pid);
        if (target.fd < 0) {
            target.standing = target.error == ESRCH ? Standing::Gone : Standing::Unreachable;
            continue;
        }
        // Read after the pidfd was opened: the same start time means the pidfd is that process.
        const std::optional<ProcStat> now = read_proc_stat("/proc", user.pid);
        if (!now || now->start_time != user.start_time) {
            target.standing = Standing::Gone;
        }
    }
    signal_all(targets, SIGTERM);
    signal_all(targets, SIGCONT);
    wait_for_ends(targets, grace_ms);
    signal_all(targets, SIGKILL);
    wait_for_ends(targets, kKernelGraceMs);
    EndReport report;
    for (std::size_t i = 0; i < to_end.size(); ++i) {
        const ProgramName name{to_end[i].pid, to_end[i].comm};
        (targets[i].standing == Standing::Gone ? report.ended : report.not_ended).push_back(name);
    }
    return report;
}

} // namespace vermilion
