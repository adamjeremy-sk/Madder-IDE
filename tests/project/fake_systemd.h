// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A fake systemd user manager for the tests of the guard's install, on a private bus standing in
// for the user bus, and logind's linger on another standing in for the system bus (each a
// private_bus.h), served from a thread and main context of its own, writing down every call.

#pragma once

#include <gio/gio.h>

#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "private_bus.h"

namespace fake_systemd {

// One call the fake received, in order (property reads are not counted).
struct Call {
    std::string bus;       // "user" or "system"
    std::string method;    // "StartUnit"
    std::string arguments; // as GLib prints them: "('vermilion-guard.service', 'replace')"
};

// The fake. The user manager finds unit files in the folders it is given, as systemd searches its
// unit path: EnableUnitFiles and DisableUnitFiles of a name with no file there fail with
// NoSuchUnit, as systemd does; StartUnit fails with NoSuchUnit unless the file was there at the
// last Reload (the manager reads unit files only when reloaded), and so does RestartUnit; both
// make the unit active, StopUnit inactive; StopUnit and GetUnit of a unit never loaded fail with
// NoSuchUnit. logind knows one person, `uid`: GetUser of another fails with NoSuchUser;
// SetUserLinger of the person sets their Linger. Not copyable.
class FakeSystemd {
public:
    FakeSystemd(std::vector<std::string> unit_folders, guint32 uid);
    ~FakeSystemd();
    FakeSystemd(const FakeSystemd&) = delete;
    FakeSystemd& operator=(const FakeSystemd&) = delete;

    // New connections to the two private buses (the caller unrefs them); null without a bus.
    GDBusConnection* connect_user() const;
    GDBusConnection* connect_system() const;
    const std::string& system_address() const { return system_address_; }

    void set_linger(bool linger);
    // The next call of `method` ("StartUnit") fails with the D-Bus error `name` and `message`.
    void fail_next(const std::string& method, const std::string& name, const std::string& message);
    // The next call of `method` is never answered (until the fake goes).
    void hold_next(const std::string& method);
    // The user manager leaves the bus, as when it is not running.
    void leave_user_bus();
    // Whether starting vermilion-guard.service starts a stand-in guard (true at first): a
    // connection of its own on the user bus that owns the guard's name and answers Ping.
    void set_guard_starts(bool starts);
    // Gives the unit `name` the ActiveState `state`, as if it had been loaded.
    void set_active_state(const std::string& name, const std::string& state);

    std::vector<Call> calls() const;
    bool linger() const;
    bool enabled(const std::string& name) const;
    std::string active_state(const std::string& name) const; // "" for a unit never loaded

private:
    void on_service(const std::function<void()>& job) const; // runs it on the fake's thread
    void serve();
    void start(); // on the thread: connects to both buses, exports the objects, takes the names
    std::string unit_object(const std::string& name);     // the unit's object, exported when new
    std::string unit_file(const std::string& name) const; // its file in a folder, or ""
    bool intercept(const std::string& bus, const char* method, GVariant* parameters,
                   GDBusMethodInvocation* invocation);
    void answer_user(const char* method, GVariant* parameters, GDBusMethodInvocation* invocation);
    void answer_system(const char* method, GVariant* parameters, GDBusMethodInvocation* invocation);
    void guard_runs(bool runs); // the stand-in guard comes or goes

    static void on_user_call(GDBusConnection*, const char*, const char*, const char*,
                             const char* method, GVariant* parameters,
                             GDBusMethodInvocation* invocation, gpointer self);
    static void on_system_call(GDBusConnection*, const char*, const char*, const char*,
                               const char* method, GVariant* parameters,
                               GDBusMethodInvocation* invocation, gpointer self);
    static GVariant* on_get(GDBusConnection*, const char*, const char* object, const char*,
                            const char* name, GError** error, gpointer self);

    std::vector<std::string> folders_;
    guint32 uid_ = 0;
    test_bus::PrivateBus* user_bus_ = nullptr;
    test_bus::PrivateBus* system_bus_ = nullptr;
    std::string user_address_;
    std::string system_address_;
    GMainContext* context_ = nullptr;
    GMainLoop* loop_ = nullptr;
    GDBusNodeInfo* node_ = nullptr;
    GDBusInterfaceVTable user_vtable_{};
    GDBusInterfaceVTable system_vtable_{};
    std::thread thread_;
    // Touched only on the fake's thread.
    GDBusConnection* user_ = nullptr;
    GDBusConnection* system_ = nullptr;
    GDBusConnection* guard_ = nullptr; // the stand-in guard's, while it runs
    bool guard_starts_ = true;
    std::vector<Call> calls_;
    std::map<std::string, std::vector<std::string>> failures_; // by method: {name, message}
    std::set<std::string> holds_;                              // methods to hold
    std::deque<GDBusMethodInvocation*> held_;
    std::set<std::string> loaded_;                    // the unit files seen at the last Reload
    std::set<std::string> enabled_;                   // by name
    std::map<std::string, std::string> states_;       // ActiveState by name
    std::map<std::string, std::string> unit_objects_; // name by object path
    bool linger_ = false;
};

// Runs `name` through systemd's and logind's escaping of object path labels: letters and digits
// stay (a digit first does not), anything else becomes _ and its two hexadecimal digits.
std::string escaped_label(const std::string& name);

} // namespace fake_systemd
