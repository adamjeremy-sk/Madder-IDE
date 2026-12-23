// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The person's sessions: listed, followed through logind's signals, an IDE's session asked for by
// its pid, and a session's screen locked.

#include "apps/vermilion-guard/logind_sessions.h"

#include <gio/gio.h>

#include <utility>

#include "apps/vermilion-guard/logind_watch.h"
#include "project/system_bus.h"
#include "project/systemd_user.h"

namespace vermilion {

namespace {

constexpr const char* kProperties = "org.freedesktop.DBus.Properties";
constexpr const char* kNotALoginReason = "logind's session is not one of the person's logins";
constexpr const char* kNoSessionReason = "logind knows no session of the person's for it";

} // namespace

struct LogindSessions::Link {
    LogindSessions* sessions = nullptr;
};

// A call that is out: the sessions it answers, what to do with the answer, and its method.
struct LogindSessions::Ask {
    std::shared_ptr<Link> link;
    Then then;
    const char* method = "";
};

// The GLib callbacks, which reach the sessions through their link.
struct LogindSessions::Callbacks {
    static void free_link(gpointer link) { delete static_cast<std::shared_ptr<Link>*>(link); }

    static void signalled(GDBusConnection*, const char*, const char* path, const char*,
                          const char* name, GVariant* arguments, gpointer link) {
        if (LogindSessions* sessions = (*static_cast<std::shared_ptr<Link>*>(link))->sessions) {
            sessions->on_signal(name, path, arguments);
        }
    }

    static void answered(GObject* bus, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ask> ask(static_cast<Ask*>(data));
        g_autoptr(GError) error = nullptr;
        g_autoptr(GVariant) answer =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, &error);
        if (ask->link->sessions == nullptr) {
            return; // the sessions have gone; their calls were cancelled
        }
        const std::string reason = answer != nullptr
                                       ? ""
                                       : bus_failure_reason(error, "logind", ask->method,
                                                            kNoLogindReason, kLogindTimedOutReason);
        ask->then(answer, reason); // last: it may destroy the sessions
    }
};

bool is_login_session_class(std::string_view class_name) {
    return class_name == "user" || class_name == "user-early" || class_name == "user-incomplete" ||
           class_name == "user-light" || class_name == "user-early-light";
}

std::optional<LogindSession> parse_logind_session(GVariant* properties, const std::string& path,
                                                  uid_t uid) {
    if (!g_variant_is_of_type(properties, G_VARIANT_TYPE_VARDICT)) {
        return std::nullopt;
    }
    const char* id = nullptr;
    guint32 user = 0;
    const char* user_path = nullptr;
    const char* class_name = nullptr;
    const char* type = nullptr;
    guint32 leader = 0;
    gboolean locked = FALSE;
    if (!g_variant_lookup(properties, "Id", "&s", &id) ||
        !g_variant_lookup(properties, "User", "(u&o)", &user, &user_path) ||
        !g_variant_lookup(properties, "Class", "&s", &class_name) ||
        !g_variant_lookup(properties, "Type", "&s", &type) ||
        !g_variant_lookup(properties, "Leader", "u", &leader) ||
        !g_variant_lookup(properties, "LockedHint", "b", &locked) || user != uid ||
        !is_login_session_class(class_name)) {
        return std::nullopt;
    }
    const char* state = "";
    g_variant_lookup(properties, "State", "&s", &state);
    return LogindSession{id, path, user, type, leader, locked != FALSE, state};
}

LogindSessions::LogindSessions(GDBusConnection* system_bus, uid_t uid, LogindSessionsEvents events,
                               int call_ms)
    : bus_(G_DBUS_CONNECTION(g_object_ref(system_bus))), uid_(uid), events_(std::move(events)),
      call_ms_(call_ms), cancellable_(g_cancellable_new()),
      link_(std::make_shared<Link>(Link{this})) {}

LogindSessions::~LogindSessions() {
    link_->sessions = nullptr;
    if (relist_ != nullptr) {
        g_source_destroy(relist_);
        g_source_unref(relist_);
    }
    g_cancellable_cancel(cancellable_);
    for (const unsigned subscription : {manager_subscription_, properties_subscription_}) {
        if (subscription != 0) {
            g_dbus_connection_signal_unsubscribe(bus_, subscription);
        }
    }
    g_object_unref(cancellable_);
    g_object_unref(bus_);
}

void LogindSessions::start() {
    manager_subscription_ = g_dbus_connection_signal_subscribe(
        bus_, kLogindBusName, kLogindManager, nullptr, kLogindPath, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, Callbacks::signalled, new std::shared_ptr<Link>(link_),
        Callbacks::free_link);
    properties_subscription_ = g_dbus_connection_signal_subscribe(
        bus_, kLogindBusName, kProperties, "PropertiesChanged", nullptr, kLogindSession,
        G_DBUS_SIGNAL_FLAGS_NONE, Callbacks::signalled, new std::shared_ptr<Link>(link_),
        Callbacks::free_link);
    list();
}

void LogindSessions::list() {
    ask(kLogindPath, kLogindManager, "ListSessions", nullptr, "(a(susso))",
        [this](GVariant* answer, const std::string&) {
            if (answer == nullptr) { // logind restarting: asked again, while SessionNew still tells
                relist_ = g_timeout_source_new(static_cast<guint>(call_ms_));
                g_source_set_callback(
                    relist_,
                    [](gpointer self) {
                        auto* sessions = static_cast<LogindSessions*>(self);
                        g_source_unref(sessions->relist_);
                        sessions->relist_ = nullptr;
                        sessions->list();
                        return G_SOURCE_REMOVE;
                    },
                    this, nullptr);
                g_source_attach(relist_, g_main_context_get_thread_default());
                return;
            }
            g_autoptr(GVariantIter) list = nullptr;
            g_variant_get(answer, "(a(susso))", &list);
            const char* id = nullptr;
            guint32 user = 0;
            const char* path = nullptr;
            while (g_variant_iter_next(list, "(&su&s&s&o)", &id, &user, nullptr, nullptr, &path)) {
                if (user == uid_) {
                    fetch(id, path, false);
                }
            }
        });
}

void LogindSessions::session_of(std::uint32_t pid,
                                std::function<void(Result<LogindSession>)> done) {
    auto found = [this, done](Result<LogindSession> session) {
        if (session) {
            sessions_.insert_or_assign(session.value().id, session.value());
        }
        done(std::move(session));
    };
    ask(kLogindPath, kLogindManager, "GetSessionByPID", g_variant_new("(u)", pid), "(o)",
        [this, found](GVariant* answer, const std::string&) {
            if (answer == nullptr) {
                display_session(found); // NoSessionForPID: started in a scope of its own
                return;
            }
            const char* path = nullptr;
            g_variant_get(answer, "(&o)", &path);
            properties_of(path, [this, found](Result<LogindSession> session) {
                if (session || session.error().message != kNotALoginReason) {
                    found(std::move(session)); // a session that ended meanwhile is no other's
                } else {
                    display_session(found);
                }
            });
        });
}

void LogindSessions::lock(const LogindSession& session, std::function<void(Status)> done) {
    ask(session.path, kLogindSession, "Lock", nullptr, "()",
        [done](GVariant* answer, const std::string& reason) {
            if (done) {
                done(answer != nullptr ? ok_status() : Status::err(Error{reason}));
            }
        });
}

void LogindSessions::ask(const std::string& path, const char* interface, const char* method,
                         GVariant* parameters, const char* reply_type, Then then) {
    g_dbus_connection_call(bus_, kLogindBusName, path.c_str(), interface, method, parameters,
                           G_VARIANT_TYPE(reply_type), G_DBUS_CALL_FLAGS_NONE, call_ms_,
                           cancellable_, Callbacks::answered,
                           new Ask{link_, std::move(then), method});
}

void LogindSessions::fetch(const std::string& id, const std::string& path, bool announce) {
    pending_.insert(id);
    properties_of(path, [this, id, announce](Result<LogindSession> session) {
        if (pending_.erase(id) == 0 || !session) {
            return; // it ended meanwhile, or it is not one of the person's logins
        }
        sessions_.insert_or_assign(session.value().id, session.value());
        const auto added = events_.added;
        if (announce && added) {
            added(session.value()); // last: it may destroy the sessions
        }
    });
}

void LogindSessions::properties_of(const std::string& path,
                                   std::function<void(Result<LogindSession>)> done) {
    ask(path, kProperties, "GetAll", g_variant_new("(s)", kLogindSession), "(a{sv})",
        [this, path, done](GVariant* answer, const std::string& reason) {
            if (answer == nullptr) {
                done(Result<LogindSession>::err(Error{reason}));
                return;
            }
            g_autoptr(GVariant) properties = g_variant_get_child_value(answer, 0);
            const std::optional<LogindSession> session =
                parse_logind_session(properties, path, uid_);
            done(session ? Result<LogindSession>::ok(*session)
                         : Result<LogindSession>::err(Error{kNotALoginReason}));
        });
}

void LogindSessions::display_session(std::function<void(Result<LogindSession>)> done) {
    ask(kLogindPath, kLogindManager, "GetUser", g_variant_new("(u)", uid_), "(o)",
        [this, done](GVariant* answer, const std::string& reason) {
            if (answer == nullptr) {
                done(Result<LogindSession>::err(Error{reason}));
                return;
            }
            const char* user = nullptr;
            g_variant_get(answer, "(&o)", &user);
            ask(user, kProperties, "Get", g_variant_new("(ss)", kLogindUser, "Display"), "(v)",
                [this, done](GVariant* answer, const std::string& reason) {
                    g_autoptr(GVariant) display = nullptr;
                    if (answer != nullptr) {
                        g_variant_get(answer, "(v)", &display);
                    }
                    const char* id = "";
                    const char* path = nullptr;
                    if (display != nullptr &&
                        g_variant_is_of_type(display, G_VARIANT_TYPE("(so)"))) {
                        g_variant_get(display, "(&s&o)", &id, &path);
                    }
                    if (*id == '\0') {
                        done(Result<LogindSession>::err(
                            Error{answer == nullptr ? reason : kNoSessionReason}));
                        return;
                    }
                    properties_of(path, done);
                });
        });
}

void LogindSessions::on_signal(const char* name, const char* path, GVariant* arguments) {
    if (g_variant_is_of_type(arguments, G_VARIANT_TYPE("(so)"))) {
        const char* id = nullptr;
        const char* object = nullptr;
        g_variant_get(arguments, "(&s&o)", &id, &object);
        if (g_str_equal(name, "SessionNew")) {
            fetch(id, object, true);
        } else if (g_str_equal(name, "SessionRemoved")) {
            const std::string ended = id;
            pending_.erase(ended);
            const auto removed = events_.removed;
            if (sessions_.erase(ended) != 0 && removed) {
                removed(ended); // last: it may destroy the sessions
            }
        }
        return;
    }
    gboolean locked = FALSE;
    g_autoptr(GVariant) changed =
        g_str_equal(name, "PropertiesChanged") &&
                g_variant_is_of_type(arguments, G_VARIANT_TYPE("(sa{sv}as)"))
            ? g_variant_get_child_value(arguments, 1)
            : nullptr;
    if (changed == nullptr || !g_variant_lookup(changed, "LockedHint", "b", &locked)) {
        return;
    }
    for (auto& [id, session] : sessions_) {
        if (session.path == path && session.locked_hint != (locked != FALSE)) {
            session.locked_hint = locked != FALSE;
            const std::string which = id;
            const auto locked_hint = events_.locked_hint;
            if (locked_hint) {
                locked_hint(which, locked != FALSE); // last: it may destroy the sessions
            }
            return;
        }
    }
}

} // namespace vermilion
