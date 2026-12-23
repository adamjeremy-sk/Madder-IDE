// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fake Mutter: its private bus, its name and idle monitor object, GetIdletime's answers and the
// user-active watches.

#include "fake_mutter.h"
#include "private_bus.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <utility>

namespace fake_mutter {
namespace {

// The parts of Mutter's idle monitor that the guard uses, as Mutter's own
// data/dbus-interfaces/org.gnome.Mutter.IdleMonitor.xml declares them.
constexpr const char* kInterface = R"(<node>
  <interface name="org.gnome.Mutter.IdleMonitor">
    <method name="GetIdletime"><arg name="idletime" direction="out" type="t"/></method>
    <method name="AddUserActiveWatch"><arg name="id" direction="out" type="u"/></method>
    <method name="RemoveWatch"><arg name="id" direction="in" type="u"/></method>
    <signal name="WatchFired"><arg name="id" type="u"/></signal>
  </interface>
</node>)";

} // namespace

FakeMutter::FakeMutter() {
    g_autofree char* daemon = g_find_program_in_path("dbus-daemon");
    if (daemon == nullptr) {
        ADD_FAILURE() << "the fake Mutter needs dbus-daemon";
        return;
    }
    node_ = g_dbus_node_info_new_for_xml(kInterface, nullptr);
    vtable_.method_call = on_call;
    bus_ = test_bus::private_bus_up();
    address_ = test_bus::private_bus_address(bus_);
}

FakeMutter::~FakeMutter() {
    leave();
    if (bus_ != nullptr) {
        test_bus::private_bus_down(bus_);
        g_dbus_node_info_unref(node_);
    }
}

GDBusConnection* FakeMutter::connect() const {
    if (address_.empty()) {
        return nullptr;
    }
    return g_dbus_connection_new_for_address_sync(
        address_.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
}

void FakeMutter::serve() {
    connection_ = connect();
    ASSERT_NE(connection_, nullptr);
    registration_ = g_dbus_connection_register_object(
        connection_, "/org/gnome/Mutter/IdleMonitor/Core",
        g_dbus_node_info_lookup_interface(node_, "org.gnome.Mutter.IdleMonitor"), &vtable_, this,
        nullptr, nullptr);
    g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
        connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "RequestName", g_variant_new("(su)", "org.gnome.Mutter.IdleMonitor", 4u),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    ASSERT_NE(owned, nullptr);
}

void FakeMutter::leave() {
    for (GDBusMethodInvocation* invocation : held_) {
        g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.Failed",
                                                   "gone");
    }
    held_.clear();
    if (connection_ != nullptr) {
        g_dbus_connection_unregister_object(connection_, registration_);
        g_dbus_connection_close_sync(connection_, nullptr, nullptr);
        g_object_unref(connection_);
        connection_ = nullptr;
    }
}

void FakeMutter::release() {
    for (GDBusMethodInvocation* invocation : held_) {
        answer_idle(invocation);
    }
    held_.clear();
}

void FakeMutter::user_active() {
    last_input_us_ = g_get_monotonic_time();
    for (const auto& [id, owner] : std::exchange(watches_, {})) {
        g_dbus_connection_emit_signal(
            connection_, owner.c_str(), "/org/gnome/Mutter/IdleMonitor/Core",
            "org.gnome.Mutter.IdleMonitor", "WatchFired", g_variant_new("(u)", id), nullptr);
    }
}

void FakeMutter::on_call(GDBusConnection* /*connection*/, const gchar* sender,
                         const gchar* /*path*/, const gchar* /*interface*/, const gchar* method,
                         GVariant* parameters, GDBusMethodInvocation* invocation, gpointer data) {
    auto* self = static_cast<FakeMutter*>(data);
    const std::string call = method;
    ++self->calls_;
    self->watch_calls_ += call == "AddUserActiveWatch" ? 1 : 0;
    if (self->answer_ == Answer::Hold) {
        self->held_.push_back(invocation);
    } else if (self->answer_ == Answer::Error) {
        g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.Failed",
                                                   "refused");
    } else if (call == "AddUserActiveWatch") {
        self->watches_[self->next_watch_] = sender;
        g_dbus_method_invocation_return_value(invocation,
                                              g_variant_new("(u)", self->next_watch_++));
    } else if (call == "RemoveWatch") {
        guint32 id = 0;
        g_variant_get(parameters, "(u)", &id);
        self->watches_.erase(id);
        g_dbus_method_invocation_return_value(invocation, nullptr);
    } else {
        self->answer_idle(invocation);
    }
}

void FakeMutter::answer_idle(GDBusMethodInvocation* invocation) const {
    // As meta_idle_monitor_get_idletime(): (now - last event) / 1000.
    const gint64 idle_us = std::max<gint64>(0, g_get_monotonic_time() - last_input_us_);
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(t)", static_cast<guint64>(idle_us / 1000)));
}

} // namespace fake_mutter
