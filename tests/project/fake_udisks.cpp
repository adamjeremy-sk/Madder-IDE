// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fake udisks: its interfaces on a private bus, its thread, its objects, and the tests' side.

#include "fake_udisks.h"
#include "private_bus.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cstring>
#include <future>

namespace fake_udisks {

namespace {

constexpr const char* kPrefix = "org.freedesktop.UDisks2.";

// udisks' interfaces as far as Vermilion uses them, with their real signatures, so GDBus refuses
// a call made with any other.
constexpr const char* kInterfaces = R"xml(<node>
<interface name='org.freedesktop.DBus.ObjectManager'>
 <method name='GetManagedObjects'><arg type='a{oa{sa{sv}}}' direction='out'/></method>
</interface>
<interface name='org.freedesktop.UDisks2.Manager'>
 <method name='LoopSetup'><arg type='h'/><arg type='a{sv}'/><arg type='o' direction='out'/></method>
</interface>
<interface name='org.freedesktop.UDisks2.Block'>
 <method name='Format'><arg type='s'/><arg type='a{sv}'/></method>
 <property name='Device' type='ay' access='read'/>
 <property name='DeviceNumber' type='t' access='read'/>
 <property name='IdType' type='s' access='read'/>
 <property name='IdUUID' type='s' access='read'/>
 <property name='CryptoBackingDevice' type='o' access='read'/>
</interface>
<interface name='org.freedesktop.UDisks2.Loop'>
 <method name='Delete'><arg type='a{sv}'/></method>
 <method name='SetAutoclear'><arg type='b'/><arg type='a{sv}'/></method>
 <property name='BackingFile' type='ay' access='read'/>
 <property name='Autoclear' type='b' access='read'/>
 <property name='SetupByUID' type='u' access='read'/>
</interface>
<interface name='org.freedesktop.UDisks2.Encrypted'>
 <method name='Unlock'><arg type='s'/><arg type='a{sv}'/><arg type='o' direction='out'/></method>
 <method name='Lock'><arg type='a{sv}'/></method>
 <method name='Resize'><arg type='t'/><arg type='a{sv}'/></method>
</interface>
<interface name='org.freedesktop.UDisks2.Filesystem'>
 <method name='SetLabel'><arg type='s'/><arg type='a{sv}'/></method>
 <method name='Mount'><arg type='a{sv}'/><arg type='s' direction='out'/></method>
 <method name='Unmount'><arg type='a{sv}'/></method>
 <method name='Resize'><arg type='t'/><arg type='a{sv}'/></method>
 <property name='MountPoints' type='aay' access='read'/>
</interface>
</node>)xml";

std::string last_word(const char* interface) {
    const char* dot = std::strrchr(interface, '.');
    return dot != nullptr ? dot + 1 : interface;
}

} // namespace

FakeUdisks::FakeUdisks() {
    g_autofree char* daemon = g_find_program_in_path("dbus-daemon");
    if (daemon == nullptr) {
        ADD_FAILURE() << "the fake udisks needs dbus-daemon";
        return;
    }
    node_ = g_dbus_node_info_new_for_xml(kInterfaces, nullptr);
    vtable_.method_call = on_call;
    vtable_.get_property = on_get;
    bus_ = test_bus::private_bus_up();
    address_ = test_bus::private_bus_address(bus_);
    context_ = g_main_context_new();
    loop_ = g_main_loop_new(context_, FALSE);
    thread_ = std::thread([this] { serve(); });
    on_service([this] { start(); });
}

FakeUdisks::~FakeUdisks() {
    if (thread_.joinable()) {
        g_main_loop_quit(loop_);
        thread_.join();
    }
    if (connection_ != nullptr) {
        g_dbus_connection_close_sync(connection_, nullptr, nullptr);
        g_object_unref(connection_);
    }
    for (const auto& [loop, fd] : files_) {
        ::close(fd);
    }
    objects_.clear();
    if (bus_ != nullptr) {
        g_main_loop_unref(loop_);
        g_main_context_unref(context_);
        test_bus::private_bus_down(bus_);
        g_dbus_node_info_unref(node_);
    }
}

void FakeUdisks::serve() {
    g_main_context_push_thread_default(context_);
    g_main_loop_run(loop_);
    for (const auto& [object, ids] : registrations_) {
        for (const guint id : ids) {
            g_dbus_connection_unregister_object(connection_, id);
        }
    }
    g_main_context_pop_thread_default(context_);
}

void FakeUdisks::start() {
    connection_ = connect();
    ASSERT_NE(connection_, nullptr);
    registrations_["/org/freedesktop/UDisks2"].push_back(g_dbus_connection_register_object(
        connection_, "/org/freedesktop/UDisks2",
        g_dbus_node_info_lookup_interface(node_, "org.freedesktop.DBus.ObjectManager"), &vtable_,
        this, nullptr, nullptr));
    add("/org/freedesktop/UDisks2/Manager", {"Manager"});
    request_name();
}

void FakeUdisks::request_name() {
    g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
        connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "RequestName", g_variant_new("(su)", "org.freedesktop.UDisks2", 4u), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    ASSERT_NE(owned, nullptr);
}

void FakeUdisks::take_name() {
    on_service([this] { request_name(); });
}

void FakeUdisks::on_service(const std::function<void()>& job) const {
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

GDBusConnection* FakeUdisks::connect() const {
    if (address_.empty()) {
        return nullptr;
    }
    return g_dbus_connection_new_for_address_sync(
        address_.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
}

void FakeUdisks::set_script(const Script& script) {
    on_service([&] { script_ = script; });
}

void FakeUdisks::fail_next(const std::string& method, const std::string& name,
                           const std::string& message) {
    on_service([&] { failures_.push_back({method, name, message}); });
}

void FakeUdisks::before_next(const std::string& method, std::function<void()> job) {
    on_service([&] { jobs_[method] = std::move(job); });
}

void FakeUdisks::forget() {
    on_service([&] {
        failures_.clear();
        jobs_.clear();
    });
}

std::string FakeUdisks::add_loop(const std::string& backing) {
    std::string object;
    on_service([&] { object = new_loop(backing); });
    return object;
}

void FakeUdisks::set_property(const std::string& object, const std::string& interface,
                              const std::string& name, GVariant* value) {
    on_service([&] { put(object, interface, name, value); });
}

void FakeUdisks::before_next_read(const std::string& object, const std::string& name,
                                  std::function<void()> job) {
    before_next(object + " " + name, std::move(job));
}

void FakeUdisks::lose(const std::string& object) {
    on_service([&] { remove(object); });
}

void FakeUdisks::detach(const std::string& loop) {
    on_service([&] { let_go(loop); });
}

void FakeUdisks::drop_name() {
    on_service([this] {
        g_autoptr(GVariant) released = g_dbus_connection_call_sync(
            connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
            "ReleaseName", g_variant_new("(s)", "org.freedesktop.UDisks2"), nullptr,
            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    });
}

std::vector<Call> FakeUdisks::calls() const {
    std::vector<Call> calls;
    on_service([&] { calls = calls_; });
    return calls;
}

bool FakeUdisks::has(const std::string& object) const {
    bool found = false;
    on_service([&] { found = objects_.count(object) != 0; });
    return found;
}

dev_t FakeUdisks::device_number(const std::string& object) const {
    guint64 number = 0;
    on_service([&] {
        if (GVariant* value = find(object, "Block", "DeviceNumber")) {
            number = g_variant_get_uint64(value);
        }
    });
    return static_cast<dev_t>(number);
}

int FakeUdisks::received_fd() const {
    int fd = -1;
    on_service([&] { fd = received_fd_; });
    return fd;
}

std::string FakeUdisks::add(const std::string& object, const std::vector<std::string>& interfaces) {
    for (const std::string& name : interfaces) {
        const std::string full = kPrefix + name;
        registrations_[object].push_back(g_dbus_connection_register_object(
            connection_, object.c_str(), g_dbus_node_info_lookup_interface(node_, full.c_str()),
            &vtable_, this, nullptr, nullptr));
        objects_[object][name];
    }
    return object;
}

void FakeUdisks::remove(const std::string& object) {
    for (const guint id : registrations_[object]) {
        g_dbus_connection_unregister_object(connection_, id);
    }
    registrations_.erase(object);
    objects_.erase(object);
}

GVariant* FakeUdisks::find(const std::string& object, const std::string& interface,
                           const std::string& name) const {
    const auto o = objects_.find(object);
    const auto i = o != objects_.end() ? o->second.find(interface) : Object::const_iterator();
    if (o == objects_.end() || i == o->second.end() || i->second.count(name) == 0) {
        return nullptr;
    }
    return i->second.at(name).get();
}

void FakeUdisks::put(const std::string& object, const std::string& interface,
                     const std::string& name, GVariant* value) {
    objects_[object][interface][name].reset(g_variant_take_ref(value));
}

void FakeUdisks::on_call(GDBusConnection*, const char*, const char* object, const char* interface,
                         const char* method, GVariant* parameters,
                         GDBusMethodInvocation* invocation, gpointer self) {
    static_cast<FakeUdisks*>(self)->answer(object, last_word(interface) + "." + method, parameters,
                                           invocation);
}

GVariant* FakeUdisks::on_get(GDBusConnection*, const char*, const char* object,
                             const char* interface, const char* name, GError** error,
                             gpointer self) {
    auto* fake = static_cast<FakeUdisks*>(self);
    const auto job = fake->jobs_.find(std::string(object) + " " + name);
    if (job != fake->jobs_.end()) {
        const std::function<void()> run = std::move(job->second);
        fake->jobs_.erase(job);
        run();
    }
    GVariant* value = fake->find(object, last_word(interface), name);
    if (value == nullptr) {
        g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS, "No property %s", name);
        return nullptr;
    }
    return g_variant_ref(value);
}

} // namespace fake_udisks
