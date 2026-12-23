// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's service on the bus: its object and name, each call checked and sent on, and the
// signals to one IDE.

#include "apps/vermilion-guard/guard_service.h"

#include <gio/gio.h>
#include <unistd.h>

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/drive_users.h"
#include "apps/vermilion-guard/idle_gnome.h"
#include "apps/vermilion-guard/idle_wayland.h"
#include "apps/vermilion-guard/idle_x11.h"

namespace vermilion {

namespace {

constexpr const char* kStopping = "Refused the guard's call: the guard is stopping";

void refuse(GDBusMethodInvocation* invocation, const std::string& message) {
    g_dbus_method_invocation_return_dbus_error(invocation, kGuardRefusedError,
                                               guard_text(message).c_str());
}

void answer(GDBusMethodInvocation* invocation, const GuardVariant& value = {}) {
    g_dbus_method_invocation_return_value(invocation, value.get());
}

} // namespace

// The GLib callbacks, and a Register waiting for the bus to name its caller's process.
struct GuardService::Calls {
    struct Ask {
        std::weak_ptr<char> alive;
        GuardService* service;
        GDBusMethodInvocation* invocation;
        GuardCall call;
    };

    static void method(GDBusConnection*, const char*, const char*, const char*, const char* name,
                       GVariant* arguments, GDBusMethodInvocation* invocation, gpointer self) {
        static_cast<GuardService*>(self)->on_call(invocation, name, arguments);
    }

    static void acquired(GDBusConnection*, const char*, gpointer) {
        g_message("The guard owns its name on the session bus");
    }

    static void lost(GDBusConnection*, const char*, gpointer) {
        g_message("The guard waits for its name on the session bus");
    }

    static void system_closed(GDBusConnection*, gboolean, GError*, gpointer self) {
        const auto closed = static_cast<GuardService*>(self)->setup_.system_bus_closed;
        g_warning("The guard's connection to the system bus has closed");
        if (closed) {
            closed(); // last: it may end the service
        }
    }

    static void caller(GObject* source, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ask> ask(static_cast<Ask*>(data));
        g_autoptr(GVariant) answer =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
        guint32 pid = 0;
        if (answer != nullptr) {
            g_variant_get(answer, "(u)", &pid);
        }
        if (!ask->alive.lock()) {
            return refuse(ask->invocation, kStopping);
        }
        ask->service->registered(ask->invocation, std::move(ask->call), static_cast<pid_t>(pid));
    }
};

Status check_registration_room(const std::vector<pid_t>& registered, pid_t pid) {
    const auto refused = [](const std::string& reason) {
        return Status::err(Error{"Refused the guard's call Register: " + reason});
    };
    if (registered.size() >= kMostRegistrations) {
        return refused(std::to_string(kMostRegistrations) + " IDEs are registered, the most there "
                                                            "may be");
    }
    if (static_cast<std::size_t>(std::count(registered.begin(), registered.end(), pid)) >=
        kMostRegistrationsOfAProcess) {
        return refused("this program is registered already");
    }
    return ok_status();
}

IdleMaker real_idle_maker(GDBusConnection* session_bus, std::string runtime_dir) {
    return [session_bus, runtime_dir](IdleKind kind,
                                      const GuardIde& ide) -> std::unique_ptr<IdleSource> {
        switch (kind) {
        case IdleKind::Gnome:
            return std::make_unique<GnomeIdleSource>(session_bus);
        case IdleKind::Wayland:
            return std::make_unique<WaylandIdleSource>(ide.wayland_display, runtime_dir);
        case IdleKind::X11:
            break;
        }
        return std::make_unique<X11IdleSource>(ide.display);
    };
}

GuardService::GuardService(GuardServiceSetup setup, SecureLockServices services)
    : setup_(std::move(setup)), services_(std::move(services)) {
    g_object_ref(setup_.session_bus);
    if (setup_.system_bus != nullptr) {
        g_object_ref(setup_.system_bus);
    }
    if (setup_.start_time == 0) {
        const std::optional<ProcStat> own = read_proc_stat("/proc", ::getpid());
        setup_.start_time = own ? own->start_time : 0;
    }
    if (!setup_.newest_opening) {
        setup_.newest_opening = newest_opening_number();
    }
    if (!setup_.idle) {
        setup_.idle = real_idle_maker(setup_.session_bus, setup_.runtime_dir);
    }
}

GuardService::~GuardService() {
    alive_.reset();
    for (const auto& [id, queue] : opening_) {
        for (const Opening& each : queue) {
            refuse(each.invocation, kStopping);
        }
    }
    opening_.clear();
    sweep_.reset();
    locks_.clear();
    ides_.clear();
    leaders_.clear();
    screensaver_.reset();
    sessions_.reset();
    sleep_watch_.reset();
    if (system_closed_ != 0) {
        g_signal_handler_disconnect(setup_.system_bus, system_closed_);
    }
    if (name_ != 0) {
        g_bus_unown_name(name_);
    }
    if (object_ != 0) {
        g_dbus_connection_unregister_object(setup_.session_bus, object_);
    }
    if (node_ != nullptr) {
        g_dbus_node_info_unref(node_);
    }
    if (setup_.system_bus != nullptr) {
        g_object_unref(setup_.system_bus);
    }
    g_object_unref(setup_.session_bus);
}

Status GuardService::start() {
    static const GDBusInterfaceVTable vtable = [] {
        GDBusInterfaceVTable table{};
        table.method_call = Calls::method;
        return table;
    }();
    node_ = g_dbus_node_info_new_for_xml(kGuardIntrospection, nullptr);
    g_autoptr(GError) error = nullptr;
    object_ = g_dbus_connection_register_object(
        setup_.session_bus, kGuardObjectPath, node_->interfaces[0], &vtable, this, nullptr, &error);
    if (object_ == 0) {
        return Status::err(Error{std::string("Could not export the guard's object: ") +
                                 (error != nullptr ? error->message : "unknown")});
    }
    name_ =
        g_bus_own_name_on_connection(setup_.session_bus, kGuardBusName, G_BUS_NAME_OWNER_FLAGS_NONE,
                                     Calls::acquired, Calls::lost, this, nullptr);
    if (setup_.system_bus != nullptr) {
        system_closed_ =
            g_signal_connect(setup_.system_bus, "closed", G_CALLBACK(Calls::system_closed), this);
    }
    inputs_ = read_input_store(setup_.runtime_dir);
    watch_desktop();
    login_grace_.start(setup_.times.login_grace_ms, [this] { login_check(true); });
    return ok_status();
}

std::vector<std::string> GuardService::watched() const {
    std::vector<std::string> digits;
    for (const auto& [id, ide] : ides_) {
        for (const auto& [name, container] : ide->containers) {
            digits.push_back(name);
        }
    }
    return digits;
}

std::size_t GuardService::opening() const {
    std::size_t count = 0;
    for (const auto& [id, queue] : opening_) {
        count += queue.size();
    }
    return count;
}

std::vector<std::string> GuardService::ide_ids() const {
    std::vector<std::string> ids;
    for (const auto& [id, ide] : ides_) {
        ids.push_back(id);
    }
    return ids;
}

WatchedIde* GuardService::find(const std::string& id) {
    const auto found = ides_.find(id);
    return found != ides_.end() ? found->second.get() : nullptr;
}

void GuardService::on_call(GDBusMethodInvocation* invocation, const char* method,
                           GVariant* arguments) {
    GUnixFDList* fds =
        g_dbus_message_get_unix_fd_list(g_dbus_method_invocation_get_message(invocation));
    Result<GuardCall> parsed = parse_guard_call(method, arguments, fds);
    if (!parsed) {
        return refuse(invocation, parsed.error().message);
    }
    GuardCall call = std::move(parsed).value();
    if (call.method == GuardMethod::Ping) {
        return answer(invocation, guard_ping_answer());
    }
    if (call.method == GuardMethod::Register) {
        return on_register(invocation, std::move(call));
    }
    WatchedIde* ide = find(call.id);
    if (ide == nullptr || ide->sender() != g_dbus_method_invocation_get_sender(invocation)) {
        return refuse(invocation, std::string("Refused the guard's call ") + method +
                                      ": it is not a registration of the program that called");
    }
    if (call.method == GuardMethod::ContainerOpened) {
        return on_opened(invocation, call.id, call.container);
    }
    answer(invocation); // the rest answer at once; what they start goes on after
    if (call.method == GuardMethod::Activity) {
        ide->activity();
    } else if (call.method == GuardMethod::SetWork) {
        ide->set_work(call.running);
    } else if (call.method == GuardMethod::Answer) {
        ide->process->spoke(); // in time or late: its locks spare it from now on
        if (ide->asked && ide->asked->serial == call.serial) {
            start_locks(call.id, true);
        }
    } else if (call.method == GuardMethod::ContainerClosed) {
        closed(*ide, call.digits);
    } else if (call.method == GuardMethod::Unregister) {
        unregister(call.id);
    }
}

void GuardService::on_register(GDBusMethodInvocation* invocation, GuardCall call) {
    if (!is_regular_file(call.executable.get())) {
        return refuse(invocation,
                      "Refused the guard's call Register: its executable is not a regular file");
    }
    std::vector<pid_t> pids;
    for (const auto& [id, ide] : ides_) {
        pids.push_back(ide->pid());
    }
    const Status room = check_registration_room(pids, static_cast<pid_t>(call.ide.pid));
    if (!room) {
        return refuse(invocation, room.error().message);
    }
    const char* sender = g_dbus_method_invocation_get_sender(invocation);
    g_dbus_connection_call(setup_.session_bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                           "org.freedesktop.DBus", "GetConnectionUnixProcessID",
                           g_variant_new("(s)", sender), G_VARIANT_TYPE("(u)"),
                           G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, Calls::caller,
                           new Calls::Ask{alive_, this, invocation, std::move(call)});
}

void GuardService::emit(const WatchedIde& ide, const GuardSignal& signal) {
    const GuardVariant arguments = guard_signal_arguments(signal);
    g_dbus_connection_emit_signal(setup_.session_bus, ide.sender().c_str(), kGuardObjectPath,
                                  kGuardInterface, guard_signal_name(signal.kind), arguments.get(),
                                  nullptr);
}

} // namespace vermilion
