// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fake logind: its private bus, its manager, session and user objects, and their calls.

#include "fake_logind.h"
#include "private_bus.h"

#include <fcntl.h>
#include <gio/gunixfdlist.h>
#include <gtest/gtest.h>
#include <poll.h>
#include <unistd.h>

#include <utility>

namespace fake_logind {

namespace {

constexpr const char* kManagerPath = "/org/freedesktop/login1";
constexpr const char* kManager = "org.freedesktop.login1.Manager";
constexpr const char* kSession = "org.freedesktop.login1.Session";
constexpr const char* kUser = "org.freedesktop.login1.User";

// The part of logind's interfaces that the guard uses, as logind's own introspection names it.
constexpr const char* kInterfaces = R"xml(<node>
  <interface name="org.freedesktop.login1.Manager">
    <method name="Inhibit">
      <arg type="s" direction="in"/><arg type="s" direction="in"/>
      <arg type="s" direction="in"/><arg type="s" direction="in"/>
      <arg type="h" direction="out"/>
    </method>
    <method name="ListSessions"><arg type="a(susso)" direction="out"/></method>
    <method name="GetSessionByPID">
      <arg type="u" direction="in"/><arg type="o" direction="out"/>
    </method>
    <method name="GetUser"><arg type="u" direction="in"/><arg type="o" direction="out"/></method>
    <property name="PreparingForSleep" type="b" access="read"/>
    <property name="PreparingForShutdown" type="b" access="read"/>
    <signal name="PrepareForSleep"><arg type="b"/></signal>
    <signal name="PrepareForShutdown"><arg type="b"/></signal>
    <signal name="PrepareForShutdownWithMetadata"><arg type="b"/><arg type="a{sv}"/></signal>
    <signal name="SessionNew"><arg type="s"/><arg type="o"/></signal>
    <signal name="SessionRemoved"><arg type="s"/><arg type="o"/></signal>
  </interface>
  <interface name="org.freedesktop.login1.Session">
    <method name="Lock"/>
    <signal name="Lock"/>
    <property name="Id" type="s" access="read"/>
    <property name="User" type="(uo)" access="read"/>
    <property name="Class" type="s" access="read"/>
    <property name="Type" type="s" access="read"/>
    <property name="Leader" type="u" access="read"/>
    <property name="LockedHint" type="b" access="read"/>
    <property name="State" type="s" access="read"/>
  </interface>
  <interface name="org.freedesktop.login1.User">
    <property name="Display" type="(so)" access="read"/>
  </interface>
</node>)xml";

} // namespace

std::string FakeLogind::session_path(const std::string& id) {
    std::string escaped;
    for (std::size_t i = 0; i < id.size(); ++i) {
        const auto c = static_cast<unsigned char>(id[i]);
        if (g_ascii_isalpha(c) || (g_ascii_isdigit(c) && i > 0)) {
            escaped += static_cast<char>(c);
        } else {
            char hex[4];
            g_snprintf(hex, sizeof hex, "_%02x", c);
            escaped += hex;
        }
    }
    return "/org/freedesktop/login1/session/" + escaped;
}

std::string FakeLogind::user_path(guint32 uid) {
    return "/org/freedesktop/login1/user/_" + std::to_string(uid);
}

FakeLogind::FakeLogind() {
    g_autofree char* daemon = g_find_program_in_path("dbus-daemon");
    if (daemon == nullptr) {
        ADD_FAILURE() << "the fake logind needs dbus-daemon";
        return;
    }
    node_ = g_dbus_node_info_new_for_xml(kInterfaces, nullptr);
    vtable_.method_call = on_call;
    vtable_.get_property = on_get;
    bus_ = test_bus::private_bus_up();
    address_ = test_bus::private_bus_address(bus_);
    serve();
}

FakeLogind::~FakeLogind() {
    answer_held();
    leave();
    for (const Pipe& pipe : pipes_) {
        ::close(pipe.fd);
    }
    if (bus_ != nullptr) {
        test_bus::private_bus_down(bus_);
        g_dbus_node_info_unref(node_);
    }
}

void FakeLogind::serve() {
    connection_ = connect();
    ASSERT_NE(connection_, nullptr);
    objects_[kManagerPath] = g_dbus_connection_register_object(
        connection_, kManagerPath, g_dbus_node_info_lookup_interface(node_, kManager), &vtable_,
        this, nullptr, nullptr);
    for (const auto& [path, session] : sessions_) { // a logind that comes back keeps its sessions
        objects_[path] = g_dbus_connection_register_object(
            connection_, path.c_str(), g_dbus_node_info_lookup_interface(node_, kSession), &vtable_,
            this, nullptr, nullptr);
    }
    g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
        connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "RequestName", g_variant_new("(su)", "org.freedesktop.login1", 4u), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    ASSERT_NE(owned, nullptr);
}

GDBusConnection* FakeLogind::connect() const {
    if (address_.empty()) {
        return nullptr;
    }
    return g_dbus_connection_new_for_address_sync(
        address_.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
}

void FakeLogind::leave() {
    if (connection_ == nullptr) {
        return;
    }
    for (const auto& [path, registration] : objects_) {
        g_dbus_connection_unregister_object(connection_, registration);
    }
    objects_.clear();
    g_dbus_connection_close_sync(connection_, nullptr, nullptr);
    g_clear_object(&connection_);
}

void FakeLogind::refuse_inhibit(const std::string& what, const std::string& name,
                                const std::string& message) {
    refusals_[what] = {name, message};
}

int FakeLogind::open_locks(const std::string& what) const {
    int open = 0;
    for (const Pipe& pipe : pipes_) {
        pollfd ready{pipe.fd, POLLIN, 0};
        if (pipe.what == what && ::poll(&ready, 1, 0) == 0) {
            ++open; // no hang-up: a write end is still held
        }
    }
    return open;
}

void FakeLogind::prepare(const char* name, bool start) {
    set_preparing(g_str_equal(name, "PrepareForSleep") ? "sleep" : "shutdown", start);
    GVariant* arguments = g_str_equal(name, "PrepareForShutdownWithMetadata")
                              ? g_variant_new_parsed("(%b, {'type': <'power-off'>})", start)
                              : g_variant_new("(b)", start);
    emit(kManagerPath, kManager, name, arguments);
}

void FakeLogind::add_session(const Session& session, bool announce) {
    const std::string path = session_path(session.id);
    sessions_[path] = session;
    objects_[path] = g_dbus_connection_register_object(
        connection_, path.c_str(), g_dbus_node_info_lookup_interface(node_, kSession), &vtable_,
        this, nullptr, nullptr);
    if (announce) {
        emit(kManagerPath, kManager, "SessionNew",
             g_variant_new("(so)", session.id.c_str(), path.c_str()));
    }
}

void FakeLogind::remove_session(const std::string& id) {
    const std::string path = session_path(id);
    g_dbus_connection_unregister_object(connection_, objects_[path]);
    objects_.erase(path);
    sessions_.erase(path);
    emit(kManagerPath, kManager, "SessionRemoved", g_variant_new("(so)", id.c_str(), path.c_str()));
}

void FakeLogind::set_locked_hint(const std::string& id, bool locked) {
    const std::string path = session_path(id);
    sessions_[path].locked_hint = locked;
    emit(path, "org.freedesktop.DBus.Properties", "PropertiesChanged",
         g_variant_new_parsed("(%s, {'LockedHint': <%b>}, @as [])", kSession, locked));
}

void FakeLogind::set_state(const std::string& id, const std::string& state) {
    states_[id] = state;
}

void FakeLogind::set_session_of(guint32 pid, const std::string& id) {
    pids_[pid] = id;
}

void FakeLogind::set_display(guint32 uid, const std::string& id) {
    displays_[uid] = id;
    const std::string path = user_path(uid);
    if (objects_.count(path) == 0) {
        objects_[path] = g_dbus_connection_register_object(
            connection_, path.c_str(), g_dbus_node_info_lookup_interface(node_, kUser), &vtable_,
            this, nullptr, nullptr);
    }
}

void FakeLogind::emit(const std::string& path, const char* interface, const char* name,
                      GVariant* arguments) const {
    g_dbus_connection_emit_signal(connection_, nullptr, path.c_str(), interface, name, arguments,
                                  nullptr);
}

void FakeLogind::inhibit(GVariant* parameters, GDBusMethodInvocation* invocation) {
    const char* strings[4] = {};
    g_variant_get(parameters, "(&s&s&s&s)", &strings[0], &strings[1], &strings[2], &strings[3]);
    inhibits_.push_back({strings[0], strings[1], strings[2], strings[3]});
    const auto refusal = refusals_.find(strings[0]);
    if (refusal != refusals_.end()) {
        g_dbus_method_invocation_return_dbus_error(invocation, refusal->second[0].c_str(),
                                                   refusal->second[1].c_str());
        return;
    }
    int ends[2] = {-1, -1};
    ASSERT_EQ(::pipe2(ends, O_CLOEXEC), 0);
    pipes_.push_back({strings[0], ends[0]});
    g_autoptr(GUnixFDList) fds = g_unix_fd_list_new();
    g_unix_fd_list_append(fds, ends[1], nullptr); // a copy goes with the answer
    ::close(ends[1]);
    g_dbus_method_invocation_return_value_with_unix_fd_list(invocation, g_variant_new("(h)", 0),
                                                            fds);
}

void FakeLogind::answer(const char* path, const char* method, GVariant* parameters,
                        GDBusMethodInvocation* invocation) {
    const std::string call = method;
    if (call == "Inhibit") {
        inhibit(parameters, invocation);
    } else if (call == "Lock") {
        locked_.push_back(sessions_.count(path) != 0 ? sessions_[path].id : "");
        emit(path, kSession, "Lock", nullptr);
        g_dbus_method_invocation_return_value(invocation, nullptr);
    } else if (call == "GetSessionByPID" && holding_) {
        held_.push_back(invocation);
    } else if (call == "ListSessions") {
        GVariantBuilder list;
        g_variant_builder_init(&list, G_VARIANT_TYPE("a(susso)"));
        for (const auto& [object, session] : sessions_) {
            g_variant_builder_add(&list, "(susso)", session.id.c_str(), session.uid, "person",
                                  "seat0", object.c_str());
        }
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(a(susso))", &list));
    } else {
        guint32 number = 0;
        g_variant_get(parameters, "(u)", &number);
        const auto& table = call == "GetSessionByPID" ? pids_ : displays_;
        const auto found = table.find(number);
        if (found == table.end()) {
            const bool by_pid = call == "GetSessionByPID";
            g_dbus_method_invocation_return_dbus_error(
                invocation,
                by_pid ? "org.freedesktop.login1.NoSessionForPID"
                       : "org.freedesktop.login1.NoSuchUser",
                (std::to_string(number) + (by_pid ? " belongs to no session" : " is unknown"))
                    .c_str());
            return;
        }
        const std::string object =
            call == "GetSessionByPID" ? session_path(found->second) : user_path(number);
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", object.c_str()));
    }
}

void FakeLogind::answer_held() {
    holding_ = false;
    for (GDBusMethodInvocation* invocation : std::exchange(held_, {})) {
        answer(g_dbus_method_invocation_get_object_path(invocation), "GetSessionByPID",
               g_dbus_method_invocation_get_parameters(invocation), invocation);
    }
}

GVariant* FakeLogind::property(const char* path, const char* name) const {
    const std::string property = name;
    if (property == "PreparingForSleep" || property == "PreparingForShutdown") {
        return g_variant_new_boolean(
            preparing_.count(property == "PreparingForSleep" ? "sleep" : "shutdown"));
    }
    if (property == "Display") {
        for (const auto& [uid, id] : displays_) {
            if (user_path(uid) == path) {
                return g_variant_new("(so)", id.c_str(),
                                     id.empty() ? "/" : session_path(id).c_str());
            }
        }
    }
    const auto found = sessions_.find(path); // it may have gone since the call came
    const Session session = found != sessions_.end() ? found->second : Session();
    if (property == "Id") {
        return g_variant_new_string(session.id.c_str());
    }
    if (property == "User") {
        return g_variant_new("(uo)", session.uid, user_path(session.uid).c_str());
    }
    if (property == "Class" || property == "Type") {
        return g_variant_new_string(property == "Class" ? session.class_name.c_str()
                                                        : session.type.c_str());
    }
    if (property == "Leader") {
        return g_variant_new_uint32(session.leader);
    }
    if (property == "State") {
        const auto state = states_.find(session.id);
        return g_variant_new_string(state != states_.end() ? state->second.c_str() : "active");
    }
    return g_variant_new_boolean(session.locked_hint);
}

void FakeLogind::on_call(GDBusConnection*, const char*, const char* path, const char*,
                         const char* method, GVariant* parameters,
                         GDBusMethodInvocation* invocation, gpointer self) {
    static_cast<FakeLogind*>(self)->answer(path, method, parameters, invocation);
}

GVariant* FakeLogind::on_get(GDBusConnection*, const char*, const char* path, const char*,
                             const char* name, GError**, gpointer self) {
    return static_cast<const FakeLogind*>(self)->property(path, name);
}

} // namespace fake_logind
