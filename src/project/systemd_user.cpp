// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The user manager's calls, each made through GDBus and waited for, and the words of a failed call.

#include "project/systemd_user.h"

#include <gio/gio.h>

#include <algorithm>

namespace vermilion {

namespace {

constexpr std::size_t kMostWords = 200;

struct VariantUnref {
    void operator()(GVariant* value) const { g_variant_unref(value); }
};
using Variant = std::unique_ptr<GVariant, VariantUnref>;

// A call's answer, or the name of its D-Bus error and its REASON.
struct Answer {
    Variant value;
    std::string error_name;
    std::string reason;
};

// Calls `method` of `interface` on the manager's object `path` with `parameters` (floating;
// consumed), and waits at most `timeout_ms` for an answer of `reply_type`.
Answer call(GDBusConnection* connection, int timeout_ms, const char* path, const char* interface,
            const char* method, GVariant* parameters, const char* reply_type) {
    if (connection == nullptr) {
        if (parameters != nullptr) {
            g_variant_unref(g_variant_ref_sink(parameters));
        }
        return {nullptr, {}, kNoSystemdReason};
    }
    g_autoptr(GError) error = nullptr;
    GVariant* value = g_dbus_connection_call_sync(
        connection, kSystemdBusName, path, interface, method, parameters,
        G_VARIANT_TYPE(reply_type), G_DBUS_CALL_FLAGS_NONE, timeout_ms, nullptr, &error);
    if (value != nullptr) {
        return {Variant(value), {}, {}};
    }
    g_autofree char* remote = g_dbus_error_get_remote_error(error);
    std::string name = remote != nullptr ? remote : "";
    return {nullptr, std::move(name),
            bus_failure_reason(error, "systemd", method, kNoSystemdReason, kSystemdTimedOutReason)};
}

Status done(const Answer& answer) {
    return answer.value ? ok_status() : Status::err(Error{answer.reason});
}

// The unit names as a D-Bus array of strings (floating).
GVariant* names_of(const std::vector<std::string>& names) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_STRING_ARRAY);
    for (const std::string& name : names) {
        g_variant_builder_add(&builder, "s", name.c_str());
    }
    return g_variant_builder_end(&builder);
}

} // namespace

std::string bus_failure_reason(GError* error, const char* who, const char* method,
                               const char* absent, const char* late) {
    if (error == nullptr) {
        return std::string(who) + "'s " + method + " failed";
    }
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT) ||
        g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_NO_REPLY) ||
        g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_TIMEOUT)) {
        return late;
    }
    g_autofree char* remote = g_dbus_error_get_remote_error(error);
    const std::string name = remote != nullptr ? remote : "";
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CLOSED) ||
        name == "org.freedesktop.DBus.Error.ServiceUnknown" ||
        name == "org.freedesktop.DBus.Error.NameHasNoOwner" ||
        name == "org.freedesktop.DBus.Error.Spawn.ServiceNotFound") {
        return absent;
    }
    g_dbus_error_strip_remote_error(error);
    std::string words(error->message);
    words.resize(std::min(words.size(), kMostWords));
    for (char& c : words) {
        if (c < 0x20 || c > 0x7e) {
            c = '?';
        }
    }
    return std::string(who) + "'s " + method + " failed" + (words.empty() ? "" : ": " + words);
}

void SystemdUser::Unref::operator()(GDBusConnection* connection) const {
    g_object_unref(connection);
}

SystemdUser::SystemdUser(GDBusConnection* user_bus, int timeout_ms)
    : connection_(user_bus != nullptr ? G_DBUS_CONNECTION(g_object_ref(user_bus)) : nullptr),
      timeout_ms_(timeout_ms) {}

Status SystemdUser::reload() const {
    return done(call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager, "Reload",
                     nullptr, "()"));
}

Status SystemdUser::enable_unit_files(const std::vector<std::string>& names) const {
    return done(call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager,
                     "EnableUnitFiles", g_variant_new("(@asbb)", names_of(names), FALSE, FALSE),
                     "(ba(sss))"));
}

Status SystemdUser::disable_unit_files(const std::vector<std::string>& names) const {
    const Answer answer =
        call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager, "DisableUnitFiles",
             g_variant_new("(@asb)", names_of(names), FALSE), "(a(sss))");
    return answer.error_name == kSystemdNoSuchUnit ? ok_status() : done(answer);
}

Status SystemdUser::start_unit(const std::string& name) const {
    return done(call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager, "StartUnit",
                     g_variant_new("(ss)", name.c_str(), "replace"), "(o)"));
}

Status SystemdUser::restart_unit(const std::string& name) const {
    return done(call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager, "RestartUnit",
                     g_variant_new("(ss)", name.c_str(), "replace"), "(o)"));
}

Status SystemdUser::stop_unit(const std::string& name) const {
    const Answer answer = call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager,
                               "StopUnit", g_variant_new("(ss)", name.c_str(), "replace"), "(o)");
    return answer.error_name == kSystemdNoSuchUnit ? ok_status() : done(answer);
}

Result<std::string> SystemdUser::active_state(const std::string& name) const {
    const Answer unit = call(connection_.get(), timeout_ms_, kSystemdPath, kSystemdManager,
                             "GetUnit", g_variant_new("(s)", name.c_str()), "(o)");
    if (!unit.value) {
        return unit.error_name == kSystemdNoSuchUnit ? Result<std::string>::ok("inactive")
                                                     : Result<std::string>::err(Error{unit.reason});
    }
    const char* path = nullptr;
    g_variant_get(unit.value.get(), "(&o)", &path);
    const Answer state =
        call(connection_.get(), timeout_ms_, path, "org.freedesktop.DBus.Properties", "Get",
             g_variant_new("(ss)", kSystemdUnit, "ActiveState"), "(v)");
    if (!state.value) {
        return Result<std::string>::err(Error{state.reason});
    }
    GVariant* held = nullptr;
    g_variant_get(state.value.get(), "(v)", &held);
    const Variant value(held);
    if (!g_variant_is_of_type(value.get(), G_VARIANT_TYPE_STRING)) {
        return Result<std::string>::err(Error{"systemd's ActiveState is not a string"});
    }
    return Result<std::string>::ok(g_variant_get_string(value.get(), nullptr));
}

} // namespace vermilion
