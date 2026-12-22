// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fake guard: its object on a private bus, its thread, its calls, and the tests' side.

#include "fake_guard.h"
#include "private_bus.h"

#include <gtest/gtest.h>
#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <future>

#include "project/elf_build_id.h"

namespace fake_guard {

using vermilion::GuardCall;
using vermilion::GuardMethod;
using vermilion::GuardVariant;

FakeGuard::FakeGuard() {
    g_autofree char* daemon = g_find_program_in_path("dbus-daemon");
    if (daemon == nullptr) {
        ADD_FAILURE() << "the fake guard needs dbus-daemon";
        return;
    }
    node_ = g_dbus_node_info_new_for_xml(vermilion::kGuardIntrospection, nullptr);
    vtable_.method_call = on_call;
    bus_ = test_bus::private_bus_up();
    address_ = test_bus::private_bus_address(bus_);
    context_ = g_main_context_new();
    loop_ = g_main_loop_new(context_, FALSE);
    thread_ = std::thread([this] { serve(); });
    on_service([this] { join(); });
}

FakeGuard::~FakeGuard() {
    if (thread_.joinable()) {
        on_service([this] { part(); });
        g_main_loop_quit(loop_);
        thread_.join();
    }
    if (bus_ != nullptr) {
        g_main_loop_unref(loop_);
        g_main_context_unref(context_);
        test_bus::private_bus_down(bus_);
        g_dbus_node_info_unref(node_);
    }
}

void FakeGuard::serve() {
    g_main_context_push_thread_default(context_);
    g_main_loop_run(loop_);
    g_main_context_pop_thread_default(context_);
}

void FakeGuard::join() {
    connection_ = connect();
    ASSERT_NE(connection_, nullptr);
    object_ = g_dbus_connection_register_object(
        connection_, vermilion::kGuardObjectPath,
        g_dbus_node_info_lookup_interface(node_, vermilion::kGuardInterface), &vtable_, this,
        nullptr, nullptr);
    g_autoptr(GVariant) owned = g_dbus_connection_call_sync(
        connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "RequestName", g_variant_new("(su)", vermilion::kGuardBusName, 4u), G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    ASSERT_NE(owned, nullptr);
}

void FakeGuard::part() {
    if (connection_ == nullptr) {
        return;
    }
    for (GDBusMethodInvocation* invocation : held_) {
        g_dbus_method_invocation_return_dbus_error(invocation, vermilion::kGuardRefusedError,
                                                   "the guard has gone");
    }
    held_.clear();
    for (GDBusMethodInvocation* invocation : held_registers_) {
        g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.NoReply",
                                                   "the guard has gone");
    }
    held_registers_.clear();
    g_dbus_connection_unregister_object(connection_, object_);
    g_dbus_connection_close_sync(connection_, nullptr, nullptr);
    g_clear_object(&connection_);
    pipes_.clear();
}

void FakeGuard::on_service(const std::function<void()>& job) const {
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

GDBusConnection* FakeGuard::connect() const {
    if (address_.empty()) {
        return nullptr;
    }
    return g_dbus_connection_new_for_address_sync(
        address_.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
}

void FakeGuard::leave() {
    on_service([this] { part(); });
}

void FakeGuard::come_back() {
    on_service([this] { join(); });
}

void FakeGuard::refuse_next(const std::string& method, const std::string& message) {
    on_service([&] { refusals_[method] = message; });
}

void FakeGuard::hold_pings(bool hold) {
    on_service([&] {
        holding_ = hold;
        while (!hold && !held_.empty()) {
            const GuardVariant answer = vermilion::guard_ping_answer();
            g_dbus_method_invocation_return_value(held_.front(), answer.get());
            held_.pop_front();
        }
    });
}

void FakeGuard::hold_registers() {
    on_service([this] { holding_registers_ = true; });
}

void FakeGuard::emit(const vermilion::GuardSignal& signal) {
    const GuardVariant arguments = vermilion::guard_signal_arguments(signal);
    broadcast(vermilion::guard_signal_name(signal.kind), arguments.get());
}

void FakeGuard::emit_raw(const char* name, GVariant* arguments) {
    const GuardVariant owned(g_variant_ref_sink(arguments));
    broadcast(name, owned.get());
}

void FakeGuard::broadcast(const char* name, GVariant* arguments) {
    on_service([&] {
        g_dbus_connection_emit_signal(connection_, nullptr, vermilion::kGuardObjectPath,
                                      vermilion::kGuardInterface, name, arguments, nullptr);
    });
}

std::vector<Call> FakeGuard::calls() const {
    std::vector<Call> calls;
    on_service([&] { calls = calls_; });
    return calls;
}

std::vector<Registration> FakeGuard::registrations() const {
    std::vector<Registration> registrations;
    on_service([&] { registrations = registrations_; });
    return registrations;
}

std::string FakeGuard::read_pipe(const std::string& id, std::size_t size) const {
    int fd = -1;
    on_service([&] {
        const auto pipe = pipes_.find(id);
        fd = pipe != pipes_.end() ? pipe->second.get() : -1;
    });
    std::string bytes;
    const gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (fd >= 0 && bytes.size() < size && g_get_monotonic_time() < end) {
        pollfd ready{fd, POLLIN, 0};
        if (::poll(&ready, 1, 100) <= 0) {
            continue;
        }
        char buffer[4096];
        const ssize_t got = ::read(fd, buffer, sizeof buffer);
        if (got <= 0) {
            break;
        }
        bytes.append(buffer, static_cast<std::size_t>(got));
    }
    return bytes;
}

void FakeGuard::on_call(GDBusConnection*, const char*, const char*, const char*, const char* method,
                        GVariant* arguments, GDBusMethodInvocation* invocation, gpointer self) {
    static_cast<FakeGuard*>(self)->answer(method, arguments, invocation);
}

void FakeGuard::answer(const char* method, GVariant* arguments, GDBusMethodInvocation* invocation) {
    GUnixFDList* fds =
        g_dbus_message_get_unix_fd_list(g_dbus_method_invocation_get_message(invocation));
    vermilion::Result<GuardCall> parsed = vermilion::parse_guard_call(method, arguments, fds);
    Call call{method, parsed ? parsed.value().id : "", "", parsed ? "" : parsed.error().message};
    if (call.method != "Register") {
        g_autofree char* printed = g_variant_print(arguments, FALSE);
        call.arguments = printed;
    }
    if (call.refusal.empty() && !call.id.empty() && pipes_.count(call.id) == 0) {
        call.refusal = "Refused the guard's call " + call.method + ": its id is not registered";
    }
    const auto refusal = refusals_.find(call.method);
    if (call.refusal.empty() && refusal != refusals_.end()) {
        call.refusal = refusal->second;
        refusals_.erase(refusal);
    }
    calls_.push_back(call);
    if (!call.refusal.empty()) {
        g_dbus_method_invocation_return_dbus_error(invocation, vermilion::kGuardRefusedError,
                                                   call.refusal.c_str());
        return;
    }
    GuardCall& made = parsed.value();
    GuardVariant reply(g_variant_ref_sink(g_variant_new("()")));
    if (made.method == GuardMethod::Register && holding_registers_) {
        held_registers_.push_back(invocation);
        return;
    }
    if (made.method == GuardMethod::Register) {
        const std::string id = "ide-" + std::to_string(next_id_++);
        const vermilion::Result<std::string> build_id =
            vermilion::elf_build_id(made.executable.get());
        made.executable.reset();
        registrations_.push_back(
            {id, made.ide, build_id ? build_id.value() : build_id.error().message});
        pipes_[id] = std::move(made.crash_pipe);
        reply = vermilion::guard_register_answer(id);
    } else if (made.method == GuardMethod::Unregister) {
        pipes_.erase(made.id);
    } else if (made.method == GuardMethod::Ping) {
        if (holding_) {
            held_.push_back(invocation);
            return;
        }
        reply = vermilion::guard_ping_answer();
    }
    g_dbus_method_invocation_return_value(invocation, reply.get());
}

bool iterate_until(const std::function<bool()>& done, int timeout_ms) {
    const gint64 end = g_get_monotonic_time() + gint64{timeout_ms} * 1000;
    while (!done()) {
        if (g_get_monotonic_time() >= end) {
            return false;
        }
        if (!g_main_context_iteration(nullptr, FALSE)) {
            g_usleep(1000);
        }
    }
    return true;
}

void iterate_for(int ms) {
    iterate_until([] { return false; }, ms);
}

} // namespace fake_guard
