// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A fake guard for the tests of the IDE's client: Vermilion's guard of encrypted projects on a
// private bus, served from a thread and main context of its own, checking each call
// with the protocol's parser and writing it down, reading what arrives on the crash pipes,
// emitting signals when a test asks, and leaving the bus and coming back as a restarted guard does.

#pragma once

#include <gio/gio.h>

#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "private_bus.h"
#include "project/guard_protocol.h"

namespace fake_guard {

// One call the fake received, in order.
struct Call {
    std::string method;    // "ContainerOpened"
    std::string id;        // the registration it names; empty for Register and Ping
    std::string arguments; // as GLib prints them; empty for Register (its maps are long)
    std::string refusal;   // why the fake refused it, or empty
};

// What a Register the fake accepted brought.
struct Registration {
    std::string id; // what the fake answered: "ide-1", "ide-2", ... in order
    vermilion::GuardIde ide;
    // The build ID read from the executable's descriptor, which is then closed at once, as the
    // guard does; or why it could not be read.
    std::string build_id;
};

// The fake. A call that the protocol's parser refuses, or that names an id the fake has not
// registered, is answered with kGuardRefusedError and the parser's words, and written down with
// them. Register keeps the crash pipe's read end until Unregister or leave(). Not copyable.
class FakeGuard {
public:
    FakeGuard();
    ~FakeGuard();
    FakeGuard(const FakeGuard&) = delete;
    FakeGuard& operator=(const FakeGuard&) = delete;

    // A new connection to the private bus (the caller unrefs it); null if the bus did not start.
    GDBusConnection* connect() const;

    // The guard ends: its connection closes, so its name leaves the bus, and its registrations go
    // with their crash pipes. Calls are still written down.
    void leave();
    // A new guard starts: a new connection takes the name again, with nothing registered.
    void come_back();
    // The next call of `method` ("ContainerOpened") is refused with `message`.
    void refuse_next(const std::string& method, const std::string& message);
    // While held, Ping is not answered; on release, the held ones are.
    void hold_pings(bool hold);
    // From now on Register is written down but never answered; when the guard leaves, the bus's
    // NoReply answers it, as for a peer that went.
    void hold_registers();

    // Emits `signal`, its arguments built by guard_signal_arguments().
    void emit(const vermilion::GuardSignal& signal);
    // Emits the signal `name` with `arguments` (floating; taken) as they are.
    void emit_raw(const char* name, GVariant* arguments);

    std::vector<Call> calls() const;
    std::vector<Registration> registrations() const;
    // What arrives on the crash pipe of the registration `id`: read until `size` bytes came, the
    // pipe ended, or 5 seconds passed.
    std::string read_pipe(const std::string& id, std::size_t size) const;

private:
    void on_service(const std::function<void()>& job) const; // runs it on the fake's thread
    void serve();
    void join(); // on the thread: connects, exports the object, takes the name
    void part(); // on the thread: answers held pings, closes the connection, drops registrations
    void answer(const char* method, GVariant* arguments, GDBusMethodInvocation* invocation);
    void broadcast(const char* name, GVariant* arguments); // emits it to everyone on the bus

    static void on_call(GDBusConnection*, const char*, const char*, const char*, const char* method,
                        GVariant* arguments, GDBusMethodInvocation* invocation, gpointer self);

    test_bus::PrivateBus* bus_ = nullptr;
    std::string address_;
    GMainContext* context_ = nullptr;
    GMainLoop* loop_ = nullptr;
    GDBusNodeInfo* node_ = nullptr;
    GDBusInterfaceVTable vtable_{};
    std::thread thread_;
    // Touched only on the fake's thread.
    GDBusConnection* connection_ = nullptr;
    unsigned object_ = 0;
    std::vector<Call> calls_;
    std::vector<Registration> registrations_;
    std::map<std::string, vermilion::GuardFd> pipes_; // by id: the registered ones
    std::map<std::string, std::string> refusals_;     // by method
    bool holding_ = false;
    std::deque<GDBusMethodInvocation*> held_;
    bool holding_registers_ = false;
    std::deque<GDBusMethodInvocation*> held_registers_;
    int next_id_ = 1;
};

// Runs the calling thread's default main context until `done` gives true, or for `timeout_ms` at
// most; whether `done` gave true.
bool iterate_until(const std::function<bool()>& done, int timeout_ms = 5000);

// Runs the calling thread's default main context for `ms`.
void iterate_for(int ms);

} // namespace fake_guard
