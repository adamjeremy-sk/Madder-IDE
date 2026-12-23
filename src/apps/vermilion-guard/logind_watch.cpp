// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The sleep and shutdown watch: the two delay locks taken, released and taken again, and logind's
// Prepare signals passed on.

#include "apps/vermilion-guard/logind_watch.h"

#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <unistd.h>

#include <utility>

#include "project/system_bus.h"
#include "project/systemd_user.h"

namespace vermilion {

struct LogindWatch::Link {
    LogindWatch* watch = nullptr;
};

namespace {

void drop(GSource*& source) {
    if (source != nullptr) {
        g_source_destroy(source);
        g_source_unref(source);
        source = nullptr;
    }
}

} // namespace

// The GLib callbacks, which reach the watch through its link.
struct LogindWatch::Callbacks {
    // An Inhibit that is out: the watch it answers, and for which operation.
    struct Ask {
        std::shared_ptr<Link> link;
        LogindOperation operation = LogindOperation::Sleep;
    };

    static void free_link(gpointer link) { delete static_cast<std::shared_ptr<Link>*>(link); }

    static void appeared(GDBusConnection*, const char*, const char*, gpointer link) {
        if (LogindWatch* watch = (*static_cast<std::shared_ptr<Link>*>(link))->watch) {
            watch->take(LogindOperation::Sleep);
            watch->take(LogindOperation::Shutdown);
            watch->ask_preparing(LogindOperation::Sleep);
            watch->ask_preparing(LogindOperation::Shutdown);
        }
    }

    // The answer to a Get of PreparingForSleep or PreparingForShutdown.
    static void read_preparing(GObject* bus, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ask> ask(static_cast<Ask*>(data));
        g_autoptr(GVariant) answer =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, nullptr);
        LogindWatch* watch = ask->link->watch;
        if (answer == nullptr || watch == nullptr) {
            return; // not known: the signals and the locks still tell
        }
        g_autoptr(GVariant) value = nullptr;
        g_variant_get(answer, "(v)", &value);
        if (g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) &&
            (g_variant_get_boolean(value) != FALSE) != watch->lock_of(ask->operation).preparing) {
            watch->prepare(ask->operation, g_variant_get_boolean(value) != FALSE);
        }
    }

    // A retry's timer: the watch (which destroys the timer when it goes) and the operation.
    struct Retry {
        LogindWatch* watch = nullptr;
        LogindOperation operation = LogindOperation::Sleep;
    };

    static gboolean retry(gpointer data) {
        const Retry& due = *static_cast<Retry*>(data);
        due.watch->take(due.operation); // destroys this timer
        return G_SOURCE_REMOVE;
    }

    static void signalled(GDBusConnection*, const char*, const char*, const char*, const char* name,
                          GVariant* arguments, gpointer link) {
        LogindWatch* watch = (*static_cast<std::shared_ptr<Link>*>(link))->watch;
        if (watch == nullptr || !g_variant_is_of_type(arguments, G_VARIANT_TYPE("(b)"))) {
            return;
        }
        gboolean start = FALSE;
        g_variant_get(arguments, "(b)", &start);
        watch->prepare(g_str_equal(name, "PrepareForSleep") ? LogindOperation::Sleep
                                                            : LogindOperation::Shutdown,
                       start != FALSE);
    }

    static void inhibited(GObject* bus, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ask> ask(static_cast<Ask*>(data));
        g_autoptr(GError) error = nullptr;
        g_autoptr(GUnixFDList) fds = nullptr;
        g_autoptr(GVariant) answer = g_dbus_connection_call_with_unix_fd_list_finish(
            G_DBUS_CONNECTION(bus), &fds, result, &error);
        int fd = -1;
        std::string reason;
        g_autofree char* remote = error != nullptr ? g_dbus_error_get_remote_error(error) : nullptr;
        const bool running = g_strcmp0(remote, kLogindInProgress) == 0;
        if (answer != nullptr) {
            gint32 handle = -1;
            g_variant_get(answer, "(h)", &handle);
            fd = fds != nullptr ? g_unix_fd_list_get(fds, handle, nullptr) : -1;
            reason = fd < 0 ? "logind's Inhibit gave no descriptor" : "";
        } else {
            reason = bus_failure_reason(error, "logind", "Inhibit", kNoLogindReason,
                                        kLogindTimedOutReason);
        }
        LogindWatch* watch = ask->link->watch;
        if (watch == nullptr) {
            if (fd >= 0) {
                ::close(fd); // the watch has gone: so does its lock
            }
            return;
        }
        if (running) {
            watch->refused_running(ask->operation);
            return;
        }
        watch->taken(ask->operation, fd, reason);
    }
};

const char* logind_operation_word(LogindOperation operation) {
    return operation == LogindOperation::Sleep ? "sleep" : "shutdown";
}

LogindWatch::LogindWatch(GDBusConnection* system_bus, LogindWatchEvents events, int call_ms,
                         int retry_ms)
    : bus_(G_DBUS_CONNECTION(g_object_ref(system_bus))), events_(std::move(events)),
      call_ms_(call_ms), retry_ms_(retry_ms), cancellable_(g_cancellable_new()),
      link_(std::make_shared<Link>(Link{this})) {}

LogindWatch::~LogindWatch() {
    link_->watch = nullptr;
    g_cancellable_cancel(cancellable_);
    for (const unsigned subscription : subscriptions_) {
        if (subscription != 0) {
            g_dbus_connection_signal_unsubscribe(bus_, subscription);
        }
    }
    if (name_watch_ != 0) {
        g_bus_unwatch_name(name_watch_);
    }
    for (Lock& lock : locks_) {
        drop(lock.retry);
        if (lock.fd >= 0) {
            ::close(lock.fd);
        }
    }
    g_object_unref(cancellable_);
    g_object_unref(bus_);
}

void LogindWatch::start() {
    const char* signals[] = {"PrepareForSleep", "PrepareForShutdown"};
    for (std::size_t i = 0; i < subscriptions_.size(); ++i) {
        subscriptions_[i] = g_dbus_connection_signal_subscribe(
            bus_, kLogindBusName, kLogindManager, signals[i], kLogindPath, nullptr,
            G_DBUS_SIGNAL_FLAGS_NONE, Callbacks::signalled, new std::shared_ptr<Link>(link_),
            Callbacks::free_link);
    }
    take(LogindOperation::Sleep);
    take(LogindOperation::Shutdown);
    name_watch_ = g_bus_watch_name_on_connection(
        bus_, kLogindBusName, G_BUS_NAME_WATCHER_FLAGS_NONE, Callbacks::appeared, nullptr,
        new std::shared_ptr<Link>(link_), Callbacks::free_link);
}

void LogindWatch::release(LogindOperation operation) {
    Lock& lock = lock_of(operation);
    if (lock.preparing && lock.fd >= 0) {
        ::close(lock.fd);
        lock.fd = -1;
    }
}

bool LogindWatch::held(LogindOperation operation) const {
    return lock_of(operation).fd >= 0 && !g_dbus_connection_is_closed(bus_);
}

void LogindWatch::take(LogindOperation operation) {
    Lock& lock = lock_of(operation);
    drop(lock.retry);
    if (lock.taking || lock.fd >= 0) {
        return;
    }
    lock.taking = true;
    // logind answers an Inhibit it took before it sends a Prepare signal, and refuses one while
    // the operation runs (OperationInProgress), so an answer never brings a lock to an operation
    // already being prepared.
    g_dbus_connection_call_with_unix_fd_list(
        bus_, kLogindBusName, kLogindPath, kLogindManager, "Inhibit",
        g_variant_new("(ssss)", logind_operation_word(operation), kInhibitWho, kInhibitWhy,
                      "delay"),
        G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, call_ms_, nullptr, cancellable_,
        Callbacks::inhibited, new Callbacks::Ask{link_, operation});
}

void LogindWatch::taken(LogindOperation operation, int fd, const std::string& reason) {
    Lock& lock = lock_of(operation);
    lock.taking = false;
    if (fd >= 0) {
        lock.fd = fd;
        lock.told = false;
        return;
    }
    if (!lock.preparing && lock.retry == nullptr) { // during the operation, logind refuses it
        lock.retry = g_timeout_source_new(static_cast<guint>(retry_ms_));
        g_source_set_callback(lock.retry, Callbacks::retry, new Callbacks::Retry{this, operation},
                              [](gpointer retry) { delete static_cast<Callbacks::Retry*>(retry); });
        g_source_attach(lock.retry, g_main_context_get_thread_default());
    }
    const auto not_held = lock.told ? nullptr : events_.not_held;
    lock.told = true;
    if (not_held) {
        not_held(operation, reason); // last: it may destroy the watch
    }
}

void LogindWatch::ask_preparing(LogindOperation operation) {
    g_dbus_connection_call(
        bus_, kLogindBusName, kLogindPath, "org.freedesktop.DBus.Properties", "Get",
        g_variant_new("(ss)", kLogindManager,
                      operation == LogindOperation::Sleep ? "PreparingForSleep"
                                                          : "PreparingForShutdown"),
        G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, call_ms_, cancellable_,
        Callbacks::read_preparing, new Callbacks::Ask{link_, operation});
}

void LogindWatch::refused_running(LogindOperation operation) {
    Lock& lock = lock_of(operation);
    lock.taking = false;
    if (!lock.preparing) {
        prepare(operation, true); // last: it may destroy the watch
    }
}

void LogindWatch::prepare(LogindOperation operation, bool start) {
    Lock& lock = lock_of(operation);
    lock.preparing = start;
    if (start) {
        drop(lock.retry); // logind refuses a lock while it prepares; false takes it again
    }
    if (!start) {
        take(operation); // nothing to do while the last one is still open or asked for
    }
    const auto tell = start ? events_.preparing : events_.over;
    if (tell) {
        tell(operation); // last: it may destroy the watch
    }
}

LogindWatch::Lock& LogindWatch::lock_of(LogindOperation operation) {
    return locks_[static_cast<std::size_t>(operation)];
}

const LogindWatch::Lock& LogindWatch::lock_of(LogindOperation operation) const {
    return locks_[static_cast<std::size_t>(operation)];
}

} // namespace vermilion
