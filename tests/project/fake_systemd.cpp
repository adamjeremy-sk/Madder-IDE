// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fake user manager and logind's linger: their buses, their thread, their objects and calls.

#include "fake_systemd.h"
#include "private_bus.h"

#include <gtest/gtest.h>

#include <future>
#include <utility>

namespace fake_systemd {

namespace {

constexpr const char* kNoSuchUnit = "org.freedesktop.systemd1.NoSuchUnit";
constexpr const char* kUnitObjects = "/org/freedesktop/systemd1/unit/";
constexpr const char* kJob = "/org/freedesktop/systemd1/job/1";

// The calls and properties the install uses, as systemd's and logind's introspection has them
// (an argument's direction is "in" unless it says otherwise).
constexpr const char* kInterfaces = R"xml(<node>
  <interface name="org.freedesktop.systemd1.Manager">
    <method name="Reload"/>
    <method name="EnableUnitFiles">
      <arg type="as"/><arg type="b"/><arg type="b"/>
      <arg type="b" direction="out"/><arg type="a(sss)" direction="out"/>
    </method>
    <method name="DisableUnitFiles">
      <arg type="as"/><arg type="b"/><arg type="a(sss)" direction="out"/>
    </method>
    <method name="StartUnit"><arg type="s"/><arg type="s"/><arg type="o" direction="out"/></method>
    <method name="RestartUnit"><arg type="s"/><arg type="s"/><arg type="o" direction="out"/></method>
    <method name="StopUnit"><arg type="s"/><arg type="s"/><arg type="o" direction="out"/></method>
    <method name="GetUnit"><arg type="s"/><arg type="o" direction="out"/></method>
  </interface>
  <interface name="org.freedesktop.systemd1.Unit">
    <property name="ActiveState" type="s" access="read"/>
  </interface>
  <interface name="org.freedesktop.login1.Manager">
    <method name="GetUser"><arg type="u"/><arg type="o" direction="out"/></method>
    <method name="SetUserLinger"><arg type="u"/><arg type="b"/><arg type="b"/></method>
  </interface>
  <interface name="org.freedesktop.login1.User">
    <property name="Linger" type="b" access="read"/>
  </interface>
  <interface name="io.github.adamjeremy_sk.VermilionGuard1">
    <method name="Ping"><arg type="u" direction="out"/></method>
  </interface>
</node>)xml";

constexpr const char* kGuardUnit = "vermilion-guard.service";
constexpr const char* kGuardName = "io.github.adamjeremy_sk.VermilionGuard";
constexpr const char* kGuardObject = "/io/github/adamjeremy_sk/VermilionGuard";
constexpr const char* kGuardInterface = "io.github.adamjeremy_sk.VermilionGuard1";

GDBusConnection* connect_to(const std::string& address) {
    if (address.empty()) {
        return nullptr;
    }
    return g_dbus_connection_new_for_address_sync(
        address.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
}

void take_name(GDBusConnection* connection, const char* name) {
    g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
        connection, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "RequestName", g_variant_new("(su)", name, 4u), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    ASSERT_NE(owned, nullptr) << name;
}

std::string user_object(guint32 uid) {
    return "/org/freedesktop/login1/user/_" + std::to_string(uid);
}

} // namespace

std::string escaped_label(const std::string& name) {
    std::string escaped;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (g_ascii_isalpha(c) || (g_ascii_isdigit(c) && i > 0)) {
            escaped += static_cast<char>(c);
        } else {
            char hex[4];
            g_snprintf(hex, sizeof hex, "_%02x", c);
            escaped += hex;
        }
    }
    return escaped;
}

FakeSystemd::FakeSystemd(std::vector<std::string> unit_folders, guint32 uid)
    : folders_(std::move(unit_folders)), uid_(uid) {
    g_autofree char* daemon = g_find_program_in_path("dbus-daemon");
    if (daemon == nullptr) {
        ADD_FAILURE() << "the fake systemd needs dbus-daemon";
        return;
    }
    node_ = g_dbus_node_info_new_for_xml(kInterfaces, nullptr);
    user_vtable_.method_call = on_user_call;
    user_vtable_.get_property = on_get;
    system_vtable_.method_call = on_system_call;
    system_vtable_.get_property = on_get;
    user_bus_ = test_bus::private_bus_up();
    user_address_ = test_bus::private_bus_address(user_bus_);
    system_bus_ = test_bus::private_bus_up();
    system_address_ = test_bus::private_bus_address(system_bus_);
    context_ = g_main_context_new();
    loop_ = g_main_loop_new(context_, FALSE);
    thread_ = std::thread([this] { serve(); });
    on_service([this] { start(); });
}

FakeSystemd::~FakeSystemd() {
    if (thread_.joinable()) {
        on_service([this] {
            for (GDBusMethodInvocation* invocation : held_) {
                g_dbus_method_invocation_return_dbus_error(
                    invocation, "org.freedesktop.DBus.Error.Failed", "the fake has gone");
            }
            held_.clear();
            guard_runs(false);
            g_clear_object(&user_);
            g_clear_object(&system_);
        });
        g_main_loop_quit(loop_);
        thread_.join();
    }
    if (user_bus_ != nullptr) {
        g_main_loop_unref(loop_);
        g_main_context_unref(context_);
        for (test_bus::PrivateBus* bus : {system_bus_, user_bus_}) {
            test_bus::private_bus_down(bus);
        }
        g_dbus_node_info_unref(node_);
    }
}

void FakeSystemd::serve() {
    g_main_context_push_thread_default(context_);
    g_main_loop_run(loop_);
    g_main_context_pop_thread_default(context_);
}

void FakeSystemd::start() {
    user_ = connect_to(user_address_);
    system_ = connect_to(system_address_);
    ASSERT_NE(user_, nullptr);
    ASSERT_NE(system_, nullptr);
    const auto interface = [this](const char* name) {
        return g_dbus_node_info_lookup_interface(node_, name);
    };
    g_dbus_connection_register_object(user_, "/org/freedesktop/systemd1",
                                      interface("org.freedesktop.systemd1.Manager"), &user_vtable_,
                                      this, nullptr, nullptr);
    g_dbus_connection_register_object(system_, "/org/freedesktop/login1",
                                      interface("org.freedesktop.login1.Manager"), &system_vtable_,
                                      this, nullptr, nullptr);
    g_dbus_connection_register_object(system_, user_object(uid_).c_str(),
                                      interface("org.freedesktop.login1.User"), &system_vtable_,
                                      this, nullptr, nullptr);
    take_name(user_, "org.freedesktop.systemd1");
    take_name(system_, "org.freedesktop.login1");
}

void FakeSystemd::on_service(const std::function<void()>& job) const {
    if (!thread_.joinable()) {
        return;
    }
    struct Work {
        const std::function<void()>* job;
        std::promise<void> done;
    } work{&job, {}};
    std::future<void> done = work.done.get_future();
    g_main_context_invoke(
        context_,
        [](gpointer data) -> gboolean {
            auto* work = static_cast<Work*>(data);
            (*work->job)();
            work->done.set_value();
            return G_SOURCE_REMOVE;
        },
        &work);
    done.wait();
}

GDBusConnection* FakeSystemd::connect_user() const {
    return connect_to(user_address_);
}

GDBusConnection* FakeSystemd::connect_system() const {
    return connect_to(system_address_);
}

void FakeSystemd::set_linger(bool linger) {
    on_service([&] { linger_ = linger; });
}

void FakeSystemd::fail_next(const std::string& method, const std::string& name,
                            const std::string& message) {
    on_service([&] { failures_[method] = {name, message}; });
}

void FakeSystemd::hold_next(const std::string& method) {
    on_service([&] { holds_.insert(method); });
}

void FakeSystemd::guard_runs(bool runs) {
    if (!runs) {
        if (guard_ != nullptr) {
            g_dbus_connection_close_sync(guard_, nullptr, nullptr);
            g_clear_object(&guard_);
        }
        return;
    }
    if (guard_ != nullptr) {
        return;
    }
    static const GDBusInterfaceVTable answers = [] {
        GDBusInterfaceVTable table{};
        table.method_call = [](GDBusConnection*, const char*, const char*, const char*, const char*,
                               GVariant*, GDBusMethodInvocation* invocation, gpointer) {
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(u)", 1u));
        };
        return table;
    }();
    guard_ = connect_to(user_address_);
    g_dbus_connection_register_object(guard_, kGuardObject,
                                      g_dbus_node_info_lookup_interface(node_, kGuardInterface),
                                      &answers, nullptr, nullptr, nullptr);
    take_name(guard_, kGuardName);
}

void FakeSystemd::set_guard_starts(bool starts) {
    on_service([&] { guard_starts_ = starts; });
}

void FakeSystemd::leave_user_bus() {
    on_service([&] {
        g_dbus_connection_close_sync(user_, nullptr, nullptr);
        g_clear_object(&user_);
    });
}

void FakeSystemd::set_active_state(const std::string& name, const std::string& state) {
    on_service([&] {
        states_[name] = state;
        unit_object(name);
    });
}

std::vector<Call> FakeSystemd::calls() const {
    std::vector<Call> calls;
    on_service([&] { calls = calls_; });
    return calls;
}

bool FakeSystemd::linger() const {
    bool linger = false;
    on_service([&] { linger = linger_; });
    return linger;
}

bool FakeSystemd::enabled(const std::string& name) const {
    bool enabled = false;
    on_service([&] { enabled = enabled_.count(name) != 0; });
    return enabled;
}

std::string FakeSystemd::active_state(const std::string& name) const {
    std::string state;
    on_service([&] {
        const auto found = states_.find(name);
        state = found != states_.end() ? found->second : "";
    });
    return state;
}

std::string FakeSystemd::unit_object(const std::string& name) {
    const std::string path = kUnitObjects + escaped_label(name);
    if (unit_objects_.count(path) == 0 && user_ != nullptr) {
        g_dbus_connection_register_object(
            user_, path.c_str(),
            g_dbus_node_info_lookup_interface(node_, "org.freedesktop.systemd1.Unit"),
            &user_vtable_, this, nullptr, nullptr);
        unit_objects_[path] = name;
    }
    return path;
}

std::string FakeSystemd::unit_file(const std::string& name) const {
    for (const std::string& folder : folders_) {
        const std::string path = folder + "/" + name;
        if (g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR)) {
            return path;
        }
    }
    return "";
}

bool FakeSystemd::intercept(const std::string& bus, const char* method, GVariant* parameters,
                            GDBusMethodInvocation* invocation) {
    g_autofree char* printed = g_variant_print(parameters, FALSE);
    calls_.push_back({bus, method, printed});
    if (holds_.erase(method) != 0) {
        held_.push_back(invocation);
        return true;
    }
    const auto failure = failures_.find(method);
    if (failure != failures_.end()) {
        g_dbus_method_invocation_return_dbus_error(invocation, failure->second[0].c_str(),
                                                   failure->second[1].c_str());
        failures_.erase(failure);
        return true;
    }
    return false;
}

void FakeSystemd::answer_user(const char* method, GVariant* parameters,
                              GDBusMethodInvocation* invocation) {
    const std::string call = method;
    const auto refuse = [invocation](const std::string& message) {
        g_dbus_method_invocation_return_dbus_error(invocation, kNoSuchUnit, message.c_str());
    };
    if (call == "Reload") {
        loaded_.clear();
        for (const std::string& folder : folders_) {
            g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
            while (const char* name = dir != nullptr ? g_dir_read_name(dir) : nullptr) {
                loaded_.insert(name);
            }
        }
        g_dbus_method_invocation_return_value(invocation, nullptr);
    } else if (call == "EnableUnitFiles" || call == "DisableUnitFiles") {
        const bool enable = call == "EnableUnitFiles";
        GVariantBuilder changes;
        g_variant_builder_init(&changes, G_VARIANT_TYPE("a(sss)"));
        g_autoptr(GVariantIter) names = nullptr;
        g_variant_get_child(parameters, 0, "as", &names);
        const char* name = nullptr;
        while (g_variant_iter_next(names, "&s", &name)) {
            const std::string file = unit_file(name);
            if (file.empty()) {
                g_variant_builder_clear(&changes);
                refuse("Unit file " + std::string(name) + " does not exist.");
                return;
            }
            const std::string link =
                "/config/systemd/user/default.target.wants/" + std::string(name);
            g_variant_builder_add(&changes, "(sss)", enable ? "symlink" : "unlink", link.c_str(),
                                  file.c_str());
            if (enable) {
                enabled_.insert(name);
            } else {
                enabled_.erase(name);
            }
        }
        g_dbus_method_invocation_return_value(invocation,
                                              enable ? g_variant_new("(ba(sss))", TRUE, &changes)
                                                     : g_variant_new("(a(sss))", &changes));
    } else {
        const char* name = nullptr;
        g_variant_get_child(parameters, 0, "&s", &name);
        const bool known = states_.count(name) != 0;
        const bool starts = call == "StartUnit" || call == "RestartUnit";
        if (starts && loaded_.count(name) == 0) {
            refuse("Unit " + std::string(name) + " not found.");
        } else if (!starts && !known) {
            refuse("Unit " + std::string(name) + " not loaded.");
        } else if (call == "GetUnit") {
            g_dbus_method_invocation_return_value(invocation,
                                                  g_variant_new("(o)", unit_object(name).c_str()));
        } else {
            states_[name] = starts ? "active" : "inactive";
            if (std::string(name) == kGuardUnit) {
                guard_runs(starts && guard_starts_);
            }
            unit_object(name);
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", kJob));
        }
    }
}

void FakeSystemd::answer_system(const char* method, GVariant* parameters,
                                GDBusMethodInvocation* invocation) {
    guint32 uid = 0;
    g_variant_get_child(parameters, 0, "u", &uid);
    if (std::string(method) == "GetUser") {
        if (uid != uid_) {
            g_dbus_method_invocation_return_dbus_error(
                invocation, "org.freedesktop.login1.NoSuchUser",
                ("User ID " + std::to_string(uid) + " is not logged in or lingering.").c_str());
            return;
        }
        g_dbus_method_invocation_return_value(invocation,
                                              g_variant_new("(o)", user_object(uid).c_str()));
        return;
    }
    gboolean enable = FALSE;
    g_variant_get_child(parameters, 1, "b", &enable);
    if (uid == uid_) {
        linger_ = enable != FALSE;
    }
    g_dbus_method_invocation_return_value(invocation, nullptr);
}

void FakeSystemd::on_user_call(GDBusConnection*, const char*, const char*, const char*,
                               const char* method, GVariant* parameters,
                               GDBusMethodInvocation* invocation, gpointer self) {
    auto* fake = static_cast<FakeSystemd*>(self);
    if (!fake->intercept("user", method, parameters, invocation)) {
        fake->answer_user(method, parameters, invocation);
    }
}

void FakeSystemd::on_system_call(GDBusConnection*, const char*, const char*, const char*,
                                 const char* method, GVariant* parameters,
                                 GDBusMethodInvocation* invocation, gpointer self) {
    auto* fake = static_cast<FakeSystemd*>(self);
    if (!fake->intercept("system", method, parameters, invocation)) {
        fake->answer_system(method, parameters, invocation);
    }
}

GVariant* FakeSystemd::on_get(GDBusConnection*, const char*, const char* object, const char*,
                              const char* name, GError**, gpointer self) {
    auto* fake = static_cast<FakeSystemd*>(self);
    if (std::string(name) == "Linger") {
        return g_variant_new_boolean(fake->linger_);
    }
    return g_variant_new_string(fake->states_[fake->unit_objects_[object]].c_str());
}

} // namespace fake_systemd
