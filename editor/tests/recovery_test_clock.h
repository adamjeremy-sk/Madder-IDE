// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A clock for the recovery controller's tests: its time moves only when a test moves it.

#pragma once

#include <glib.h>

#include <cstddef>
#include <map>

#include "ui/recovery_clock.h"

namespace recovery_test {

// The controller's worker thread and the main loop stay real, so a test waits for their results
// with run_until(), during which this clock stands still.
class TestClock : public vermilion::ui::RecoveryClock {
public:
    ~TestClock() override {
        while (!timers_.empty()) {
            stop(timers_.begin()->first);
        }
    }

    gint64 now_us() const override { return now_us_; }

    guint start(guint delay_ms, GSourceFunc on_timer, gpointer data,
                GDestroyNotify free_data) override {
        timers_[++last_] =
            Timer{now_us_ + static_cast<gint64>(delay_ms) * 1000, on_timer, data, free_data};
        return last_;
    }

    void stop(guint timer) override {
        auto found = timers_.find(timer);
        if (found == timers_.end()) {
            return;
        }
        Timer stopped = found->second;
        timers_.erase(found);
        stopped.free_data(stopped.data);
    }

    // Moves the time forward. A timer whose time has come is called by the next run_until().
    void advance(int ms) { now_us_ += static_cast<gint64>(ms) * 1000; }

    // Calls the timers that are due and runs the main loop until done() holds, for at most
    // limit_ms of real time; true when done() holds.
    template <typename Done>
    bool run_until(Done done, int limit_ms = 9000) {
        const gint64 end = g_get_monotonic_time() + static_cast<gint64>(limit_ms) * 1000;
        while (!done() && g_get_monotonic_time() < end) {
            if (!call_one_due() && !g_main_context_iteration(nullptr, FALSE)) {
                g_usleep(1000);
            }
        }
        return done();
    }

    // Calls what is due and runs the main loop for a moment of real time, for a test that expects
    // nothing to happen.
    void settle() {
        run_until([] { return false; }, 100);
    }

    std::size_t timers() const { return timers_.size(); }

private:
    struct Timer {
        gint64 due_us = 0;
        GSourceFunc on_timer = nullptr;
        gpointer data = nullptr;
        GDestroyNotify free_data = nullptr;
    };

    bool call_one_due() {
        for (auto it = timers_.begin(); it != timers_.end(); ++it) {
            if (it->second.due_us <= now_us_) {
                Timer due = it->second;
                timers_.erase(it);
                due.on_timer(due.data);
                due.free_data(due.data);
                return true;
            }
        }
        return false;
    }

    gint64 now_us_ = 1000000; // any start but 0
    guint last_ = 0;
    std::map<guint, Timer> timers_;
};

} // namespace recovery_test
