// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A fake logind for the guard's tests: org.freedesktop.login1 on a private bus standing
// in for the system bus, served from the test's main loop: delay locks handed out as pipes whose
// closing the test sees, Prepare signals on demand, sessions that come and go with their
// LockedHint, the session of a pid, the display session of a user, and Lock written down.

#pragma once

#include <gio/gio.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "private_bus.h"

namespace fake_logind {

// A session the fake serves.
struct Session {
    std::string id;
    guint32 uid = 0;
    std::string class_name = "user";
    std::string type = "x11";
    guint32 leader = 0;
    bool locked_hint = false;
};

// One Inhibit the fake received.
struct Inhibit {
    std::string what; // "sleep"
    std::string who;
    std::string why;
    std::string mode; // "delay"
};

// The fake. Inhibit answers with the write end of a pipe and keeps its read end, so the test sees
// whether the client still holds it; a refused `what` answers with the error it was given (as
// systemd 255 refuses "sleep:shutdown" to a service with no session). GetSessionByPID of a pid not
// given fails with NoSessionForPID; GetUser of a user with no display given fails with NoSuchUser.
// It serves on the main context of the thread that made it, so the test runs the main loop for it
// to answer. Not copyable.
class FakeLogind {
public:
    FakeLogind();
    ~FakeLogind();
    FakeLogind(const FakeLogind&) = delete;
    FakeLogind& operator=(const FakeLogind&) = delete;

    // A new connection to the private bus (the caller unrefs it); null if the bus did not start.
    GDBusConnection* connect() const;
    // logind leaves the bus.
    void leave();
    // logind comes back: a new connection takes its name again, with its manager and sessions.
    void come_back() { serve(); }

    void refuse_inhibit(const std::string& what, const std::string& name,
                        const std::string& message);
    const std::vector<Inhibit>& inhibits() const { return inhibits_; }
    // Inhibit of `what` is answered again after refuse_inhibit().
    void accept_inhibit(const std::string& what) { refusals_.erase(what); }
    // How many delay locks of `what` the client holds: handed out and not closed.
    int open_locks(const std::string& what) const;
    // Emits the Manager's signal `name` ("PrepareForSleep", "PrepareForShutdown") with `start`;
    // "PrepareForShutdownWithMetadata" gets a type of "power-off" too. The Manager's
    // PreparingFor... property follows, as logind's does.
    void prepare(const char* name, bool start);
    // The Manager's PreparingForSleep ("sleep") or PreparingForShutdown ("shutdown"), with no
    // signal: an operation logind began before the client listened.
    void set_preparing(const std::string& what, bool preparing) {
        if (preparing) {
            preparing_.insert(what);
        } else {
            preparing_.erase(what);
        }
    }

    // Serves `session`; with `announce`, SessionNew tells of it.
    void add_session(const Session& session, bool announce);
    // The session `id` goes, and SessionRemoved tells of it.
    void remove_session(const std::string& id);
    // Sets the session's LockedHint and tells of it (PropertiesChanged), changed or not.
    void set_locked_hint(const std::string& id, bool locked);
    // The session's State ("active" until this is called); logind tells of no change of it.
    void set_state(const std::string& id, const std::string& state);
    // GetSessionByPID(`pid`) gives the session `id`.
    void set_session_of(guint32 pid, const std::string& id);
    // GetSessionByPID is answered only at answer_held(), as a slow logind would answer it.
    void hold_session_answers() { holding_ = true; }
    // Answers the GetSessionByPID calls held so far; later ones are answered at once.
    void answer_held();
    // The User object of `uid`, its Display the session `id` ("" for none).
    void set_display(guint32 uid, const std::string& id);
    // The sessions that got Lock, in order.
    const std::vector<std::string>& locked() const { return locked_; }

    // The object of the session `id`, escaped as logind escapes it ("3" is ".../session/_33").
    static std::string session_path(const std::string& id);
    static std::string user_path(guint32 uid);

private:
    struct Pipe {
        std::string what;
        int fd = -1; // the read end
    };

    void serve(); // connects, exports the manager and takes logind's name
    void answer(const char* path, const char* method, GVariant* parameters,
                GDBusMethodInvocation* invocation);
    void inhibit(GVariant* parameters, GDBusMethodInvocation* invocation);
    GVariant* property(const char* path, const char* name) const;
    void emit(const std::string& path, const char* interface, const char* name,
              GVariant* arguments) const;

    static void on_call(GDBusConnection*, const char*, const char* path, const char*,
                        const char* method, GVariant* parameters, GDBusMethodInvocation* invocation,
                        gpointer self);
    static GVariant* on_get(GDBusConnection*, const char*, const char* path, const char*,
                            const char* name, GError**, gpointer self);

    test_bus::PrivateBus* bus_ = nullptr;
    std::string address_;
    GDBusNodeInfo* node_ = nullptr;
    GDBusInterfaceVTable vtable_{};
    GDBusConnection* connection_ = nullptr;                    // logind's, while it serves
    std::map<std::string, unsigned> objects_;                  // registrations by path
    std::map<std::string, std::vector<std::string>> refusals_; // by what: {name, message}
    std::vector<Inhibit> inhibits_;
    std::vector<Pipe> pipes_;
    std::map<std::string, Session> sessions_;   // by path
    std::map<guint32, std::string> pids_;       // session ids by pid
    std::map<std::string, std::string> states_; // session states by id, when not "active"
    std::map<guint32, std::string> displays_;   // display session ids by uid
    std::vector<std::string> locked_;
    bool holding_ = false;
    std::set<std::string> preparing_;          // "sleep", "shutdown"
    std::vector<GDBusMethodInvocation*> held_; // GetSessionByPID calls not yet answered
};

} // namespace fake_logind
