// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A process's end seen through its pidfd: the pidfd polled in the main loop.

#include "apps/vermilion-guard/pid_watch.h"

#include <glib-unix.h>
#include <glib.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <utility>

namespace vermilion {

struct PidWatch::Callbacks {
    static gboolean ended(gpointer data) {
        auto* watch = static_cast<PidWatch*>(data);
        g_source_destroy(watch->source_);
        g_source_unref(watch->source_);
        watch->source_ = nullptr;
        const std::function<void()> ended = std::move(watch->ended_);
        if (ended) {
            ended(); // last: it may destroy the watch
        }
        return G_SOURCE_REMOVE;
    }

    static gboolean polled(int, GIOCondition, gpointer data) { return ended(data); }
};

PidWatch::PidWatch(pid_t pid, std::function<void()> ended) : ended_(std::move(ended)) {
    // glibc 2.34 on RHEL 9 has no pidfd_open() wrapper.
    pidfd_ = GuardFd(static_cast<int>(::syscall(SYS_pidfd_open, pid, 0)));
    if (pidfd_.get() >= 0) {
        source_ = g_unix_fd_source_new(pidfd_.get(), G_IO_IN);
        g_source_set_callback(source_, G_SOURCE_FUNC(Callbacks::polled), this, nullptr);
    } else {
        source_ = g_idle_source_new();
        g_source_set_callback(source_, Callbacks::ended, this, nullptr);
    }
    g_source_attach(source_, g_main_context_get_thread_default());
}

PidWatch::~PidWatch() {
    if (source_ != nullptr) {
        g_source_destroy(source_);
        g_source_unref(source_);
    }
}

} // namespace vermilion
