// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The XFCE screensaver's state: its name watched, GetActive asked, ActiveChanged followed.

#include "apps/vermilion-guard/xfce_screensaver.h"

#include <gio/gio.h>

#include <utility>

namespace vermilion {

struct XfceScreenSaverWatch::Link {
    XfceScreenSaverWatch* watch = nullptr;
};

// The GLib callbacks, which reach the watch through its link.
struct XfceScreenSaverWatch::Callbacks {
    static XfceScreenSaverWatch* watch_of(gpointer link) {
        return (*static_cast<std::shared_ptr<Link>*>(link))->watch;
    }

    static void free_link(gpointer link) { delete static_cast<std::shared_ptr<Link>*>(link); }

    static void appeared(GDBusConnection*, const char*, const char*, gpointer link) {
        XfceScreenSaverWatch* watch = watch_of(link);
        if (watch == nullptr) {
            return;
        }
        g_dbus_connection_call(watch->bus_, kXfceScreenSaverName, kXfceScreenSaverPath,
                               kXfceScreenSaverInterface, "GetActive", nullptr,
                               G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NO_AUTO_START,
                               watch->call_ms_, watch->cancellable_, answered,
                               new std::shared_ptr<Link>(watch->link_));
    }

    static void vanished(GDBusConnection*, const char*, gpointer link) {
        if (XfceScreenSaverWatch* watch = watch_of(link)) {
            watch->set(false);
        }
    }

    static void signalled(GDBusConnection*, const char*, const char*, const char*, const char*,
                          GVariant* arguments, gpointer link) {
        XfceScreenSaverWatch* watch = watch_of(link);
        if (watch != nullptr && g_variant_is_of_type(arguments, G_VARIANT_TYPE("(b)"))) {
            gboolean active = FALSE;
            g_variant_get(arguments, "(b)", &active);
            watch->set(active != FALSE);
        }
    }

    // An asking of the lock setting: the watch it answers, and which asking.
    struct LockAsk {
        std::shared_ptr<Link> link;
        unsigned asked = 0;
    };

    static void lock_answered(GObject* bus, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<LockAsk> ask(static_cast<LockAsk*>(data));
        g_autoptr(GError) error = nullptr;
        g_autoptr(GVariant) answer =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, &error);
        XfceScreenSaverWatch* watch = ask->link->watch;
        if (watch == nullptr) {
            return;
        }
        g_autofree char* remote = error != nullptr ? g_dbus_error_get_remote_error(error) : nullptr;
        bool on = g_strcmp0(remote, kXfconfUnset) == 0; // never set: the default
        if (answer != nullptr) {
            g_autoptr(GVariant) value = nullptr;
            g_variant_get(answer, "(v)", &value);
            on = g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) &&
                 g_variant_get_boolean(value) != FALSE;
        }
        watch->lock_known(ask->asked, on);
    }

    static void answered(GObject* bus, GAsyncResult* result, gpointer link) {
        g_autoptr(GVariant) answer =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, nullptr);
        XfceScreenSaverWatch* watch = watch_of(link);
        free_link(link);
        if (watch != nullptr && answer != nullptr) {
            gboolean active = FALSE;
            g_variant_get(answer, "(b)", &active);
            watch->set(active != FALSE);
        }
    }
};

XfceScreenSaverWatch::XfceScreenSaverWatch(GDBusConnection* session_bus,
                                           std::function<void(bool)> changed, int call_ms)
    : bus_(G_DBUS_CONNECTION(g_object_ref(session_bus))), changed_(std::move(changed)),
      call_ms_(call_ms), cancellable_(g_cancellable_new()),
      link_(std::make_shared<Link>(Link{this})) {}

XfceScreenSaverWatch::~XfceScreenSaverWatch() {
    link_->watch = nullptr;
    g_cancellable_cancel(cancellable_);
    if (watch_ != 0) {
        g_bus_unwatch_name(watch_);
    }
    if (subscription_ != 0) {
        g_dbus_connection_signal_unsubscribe(bus_, subscription_);
    }
    g_object_unref(cancellable_);
    g_object_unref(bus_);
}

void XfceScreenSaverWatch::start() {
    subscription_ = g_dbus_connection_signal_subscribe(
        bus_, kXfceScreenSaverName, kXfceScreenSaverInterface, "ActiveChanged",
        kXfceScreenSaverPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, Callbacks::signalled,
        new std::shared_ptr<Link>(link_), Callbacks::free_link);
    watch_ = g_bus_watch_name_on_connection(
        bus_, kXfceScreenSaverName, G_BUS_NAME_WATCHER_FLAGS_NONE, Callbacks::appeared,
        Callbacks::vanished, new std::shared_ptr<Link>(link_), Callbacks::free_link);
}

void XfceScreenSaverWatch::set(bool active) {
    if (active == active_) {
        return;
    }
    active_ = active;
    lock_on_ = false;
    ++asked_;
    if (active) {
        g_dbus_connection_call(bus_, kXfconfName, kXfconfPath, kXfconfInterface, "GetProperty",
                               g_variant_new("(ss)", kXfceScreenSaverChannel, kXfceLockEnabled),
                               G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, call_ms_,
                               cancellable_, Callbacks::lock_answered,
                               new Callbacks::LockAsk{link_, asked_});
    }
    tell();
}

void XfceScreenSaverWatch::lock_known(unsigned asked, bool on) {
    if (asked != asked_) {
        return; // the screensaver has changed since
    }
    lock_on_ = on;
    tell();
}

void XfceScreenSaverWatch::tell() {
    if (locked() == told_) {
        return;
    }
    told_ = locked();
    const auto changed = changed_;
    if (changed) {
        changed(told_); // last: it may destroy the watch
    }
}

} // namespace vermilion
