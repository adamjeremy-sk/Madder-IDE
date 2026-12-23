// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A fake Mutter for the guard's tests: org.gnome.Mutter.IdleMonitor's GetIdletime, its user-active
// watches and their WatchFired on a private bus, answered from the test's main loop as
// Mutter answers, or with an error, or held back.

#pragma once

#include <gio/gio.h>

#include <map>
#include <string>
#include <vector>

#include "private_bus.h"

namespace fake_mutter {

// How the fake answers its calls.
enum class Answer {
    Idle,  // the milliseconds since its last input
    Error, // a D-Bus error
    Hold,  // no answer until release()
};

// The fake. Its idle monitor is served on the main context of the thread that made it, so the test
// runs the main loop for it to answer. Not copyable.
class FakeMutter {
public:
    FakeMutter();
    ~FakeMutter();
    FakeMutter(const FakeMutter&) = delete;
    FakeMutter& operator=(const FakeMutter&) = delete;

    // A new connection to the private bus (the caller unrefs it); null if the bus did not start.
    GDBusConnection* connect() const;
    // Takes Mutter's name and serves the idle monitor: before this, the bus has no Mutter.
    void serve();
    // Leaves the bus, as a gnome-shell that ended.
    void leave();

    // Its last input, at `at_us` of the monotonic clock.
    void set_last_input(gint64 at_us) { last_input_us_ = at_us; }
    // The person's input now: the idle time goes back to zero and every user-active watch fires
    // (WatchFired to its owner) and ends, as meta_idle_monitor_reset_idletime() does.
    void user_active();
    // gnome-session's inhibitors changed: the idle time goes back to zero and no watch fires, as
    // meta_idle_monitor_inhibited_actions_changed() does.
    void inhibitors_changed() { last_input_us_ = g_get_monotonic_time(); }
    // The user-active watches set and not yet fired or removed.
    std::size_t watches() const { return watches_.size(); }
    void set_answer(Answer answer) { answer_ = answer; }
    // Answers the calls held so far, as Answer::Idle would.
    void release();
    // How many calls came, and how many of them were AddUserActiveWatch.
    int calls() const { return calls_; }
    int watch_calls() const { return watch_calls_; }

private:
    static void on_call(GDBusConnection* connection, const gchar* sender, const gchar* path,
                        const gchar* interface, const gchar* method, GVariant* parameters,
                        GDBusMethodInvocation* invocation, gpointer self);
    void answer_idle(GDBusMethodInvocation* invocation) const;

    test_bus::PrivateBus* bus_ = nullptr;
    std::string address_;
    GDBusNodeInfo* node_ = nullptr;
    GDBusInterfaceVTable vtable_{};
    GDBusConnection* connection_ = nullptr; // Mutter's, while it serves
    guint registration_ = 0;
    gint64 last_input_us_ = 0;
    Answer answer_ = Answer::Idle;
    int calls_ = 0;
    int watch_calls_ = 0;
    std::vector<GDBusMethodInvocation*> held_;
    std::map<guint32, std::string> watches_; // their owners, by id
    guint32 next_watch_ = 1;
};

} // namespace fake_mutter
