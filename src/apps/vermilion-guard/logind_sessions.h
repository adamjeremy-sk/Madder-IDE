// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The person's sessions as logind tells them to the guard: those there are and those that come and
// go, each with its leader and its LockedHint, the session an IDE belongs to, and a session's
// screen locked through logind.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "core/result.h"

typedef struct _GCancellable GCancellable;
typedef struct _GDBusConnection GDBusConnection;
typedef struct _GSource GSource;
typedef struct _GVariant GVariant;

namespace vermilion {

// The classes of session the guard counts: a person's logins, the ones logind can lock ("user",
// and on systemd 256 and later "user-early", "user-incomplete" for a systemd-homed login not yet
// unlocked, "user-light" and "user-early-light" for a login with an area). Never "manager" (the
// user manager's own), "greeter", "lock-screen" or "background". Pure.
bool is_login_session_class(std::string_view class_name);

// One of the person's sessions.
struct LogindSession {
    std::string id;           // "3"
    std::string path;         // its object, as logind names it
    std::uint32_t uid = 0;    // the person
    std::string type;         // "x11", "wayland", "tty", ...
    std::uint32_t leader = 0; // the pid of its leader (a session's core); 0 when logind has none
    bool locked_hint = false; // its screen locker says the screen is locked (GNOME, KDE)
    // "online", "active" or "closing" as logind gave it when asked (it tells of no change); empty
    // when not given. A session is "closing" once its leader has gone (the logout) while some
    // process of it lives on (KillUserProcesses=no, Ubuntu's default).
    std::string state;
};

// The State of a session whose person has logged out.
inline constexpr const char* kClosingSessionState = "closing";

// The session whose properties are `properties` (Session's a{sv}, from GetAll) at the object
// `path`, when it is of `uid` and of a class is_login_session_class() takes; nothing for any other
// session, or for properties of other types. Its State may be left out (empty). Pure.
std::optional<LogindSession> parse_logind_session(GVariant* properties, const std::string& path,
                                                  uid_t uid);

// What the sessions tell the guard, on the main loop. Any of them may be left empty.
struct LogindSessionsEvents {
    // A new session of the person's began (SessionNew): the guard's login check runs.
    std::function<void(const LogindSession& session)> added;
    // A session of the person's ended (SessionRemoved): the IDEs of that session are gone.
    std::function<void(const std::string& id)> removed;
    // A session's LockedHint changed.
    std::function<void(const std::string& id, bool locked)> locked_hint;
};

// The person's logins (is_login_session_class()), on a connection to the system bus that it
// keeps a reference to, used from the main thread only; nothing in it waits (each call to logind
// is allowed `call_ms`). start() lists them (ListSessions, kept to `uid`, each one's properties
// asked for) and follows SessionNew, SessionRemoved and each one's LockedHint. Not copyable.
class LogindSessions {
public:
    // `system_bus` is the system bus, never null (main refuses to start without one); once it has
    // closed nothing more is heard, and its owner handles that (it ends the guard).
    LogindSessions(GDBusConnection* system_bus, uid_t uid, LogindSessionsEvents events,
                   int call_ms);
    ~LogindSessions();
    LogindSessions(const LogindSessions&) = delete;
    LogindSessions& operator=(const LogindSessions&) = delete;

    // Follows logind's signals and lists the sessions; a list that fails (logind restarting) is
    // asked for again `call_ms` later, until it comes.
    void start();
    // The sessions known now, by their id.
    const std::map<std::string, LogindSession>& sessions() const { return sessions_; }

    // The session the process `pid` belongs to, from logind (GetSessionByPID), never from what the
    // process says; `done` gets it on the main loop, and it is known to sessions() from then on.
    // logind names a session only for the processes of its own scope, so for an IDE that the
    // desktop started in a scope of the user manager (GNOME and KDE do so) it has none; then, and
    // when the session is not one of the person's logins, it is the person's display session
    // (User.Display: the graphical session logind elected, never the user manager's own). An
    // error when there is neither, and when the session logind named ended before its properties
    // came (the IDE's own session has gone: never mapped to another). `done` is not called once the
    // sessions have gone.
    void session_of(std::uint32_t pid, std::function<void(Result<LogindSession>)> done);
    // Asks logind to lock the screen of `session` (Session.Lock: no password for one's own
    // session, even from a service with no session). logind only tells the screen locker; whether
    // it locked shows in the session's LockedHint (or in the XFCE screensaver's state). `done`,
    // which may be empty, gets the answer on the main loop.
    void lock(const LogindSession& session, std::function<void(Status)> done = {});

private:
    struct Link;
    struct Ask;
    struct Callbacks;
    friend struct Callbacks;
    using Then = std::function<void(GVariant* answer, const std::string& reason)>;

    // Calls `method` on logind's `path` without waiting; `then` gets the answer (null and the
    // reason when it failed) on the main loop, unless the sessions have gone by then.
    void ask(const std::string& path, const char* interface, const char* method,
             GVariant* parameters, const char* reply_type, Then then);
    void list(); // ListSessions, again later when it fails
    void fetch(const std::string& id, const std::string& path, bool announce);
    void properties_of(const std::string& path, std::function<void(Result<LogindSession>)> done);
    void display_session(std::function<void(Result<LogindSession>)> done);
    void on_signal(const char* name, const char* path, GVariant* arguments);

    GDBusConnection* bus_ = nullptr;
    uid_t uid_ = 0;
    LogindSessionsEvents events_;
    int call_ms_ = 0;
    GCancellable* cancellable_ = nullptr;
    std::shared_ptr<Link> link_; // the callbacks reach the sessions through it; cut when they go
    GSource* relist_ = nullptr;  // the next ListSessions after a failed one
    unsigned manager_subscription_ = 0;
    unsigned properties_subscription_ = 0;
    std::map<std::string, LogindSession> sessions_;
    std::set<std::string> pending_; // new sessions whose properties are being asked for
};

} // namespace vermilion
