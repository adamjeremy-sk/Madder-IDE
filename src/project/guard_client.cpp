// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's client on the IDE's main loop: its name watched, the registration, the calls, and
// the guard's signals.

#include "project/guard_client.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <string_view>
#include <utility>

#include "core/version.h"
#include "project/guard_settings.h"

namespace madder {

struct GuardClient::Link {
    GuardClient* client = nullptr;
};

// What an answer or a callback reaches the client by.
struct GuardClient::Ticket {
    std::shared_ptr<Link> link;
    std::uint64_t generation = 0;
    std::string digits;           // a ContainerOpened's
    std::uint64_t departures = 0; // a Register's: the guard's departures when it was sent
};

namespace {

// /proc/self/maps, cut after its last whole line within kGuardMapsLimit; empty when unreadable.
std::string own_maps() {
    GuardFd fd(::open("/proc/self/maps", O_RDONLY | O_CLOEXEC));
    std::string maps;
    char buffer[16384];
    while (fd.get() >= 0 && maps.size() <= kGuardMapsLimit) {
        const ssize_t got = ::read(fd.get(), buffer, sizeof buffer);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        maps.append(buffer, static_cast<std::size_t>(got));
    }
    if (maps.size() > kGuardMapsLimit) {
        const std::size_t end = maps.rfind('\n', kGuardMapsLimit - 1);
        maps.resize(end == std::string::npos ? 0 : end + 1);
    }
    return maps;
}

// The IDE's own pid and folders, as GLib resolves the folders.
void add_own_facts(GuardIde& ide) {
    ide.pid = static_cast<std::uint32_t>(::getpid());
    ide.config_dir = g_get_user_config_dir();
    ide.data_dir = g_get_user_data_dir();
    ide.cache_dir = g_get_user_cache_dir();
    ide.state_dir = g_get_user_state_dir();
}

GuardCall call_of(GuardMethod method, const std::string& id) {
    GuardCall call;
    call.method = method;
    call.id = id;
    return call;
}

// The guard's words when it refused, else kGuardNoAnswerReason.
std::string reason_of(GError* error) {
    g_autofree char* remote = g_dbus_error_get_remote_error(error);
    if (remote == nullptr || std::string(remote) != kGuardRefusedError) {
        return kGuardNoAnswerReason;
    }
    g_dbus_error_strip_remote_error(error);
    return guard_text(error->message);
}

} // namespace

// The GLib callbacks, which reach the client through their tickets.
struct GuardClient::Callbacks {
    static void free_ticket(gpointer ticket) { delete static_cast<Ticket*>(ticket); }

    static GuardClient* client_of(gpointer ticket) {
        return static_cast<Ticket*>(ticket)->link->client;
    }

    static void appeared(GDBusConnection*, const char*, const char*, gpointer ticket) {
        if (GuardClient* client = client_of(ticket)) {
            client->present_ = true;
            client->register_now();
        }
    }

    static void vanished(GDBusConnection*, const char*, gpointer ticket) {
        if (GuardClient* client = client_of(ticket)) {
            client->on_vanished();
        }
    }

    static void signalled(GDBusConnection*, const char*, const char*, const char*, const char* name,
                          GVariant* arguments, gpointer ticket) {
        if (GuardClient* client = client_of(ticket)) {
            client->on_signal(name, arguments);
        }
    }

    static void registered(GObject* source, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ticket> ticket(static_cast<Ticket*>(data));
        g_autoptr(GError) error = nullptr;
        const GuardVariant answer(g_dbus_connection_call_with_unix_fd_list_finish(
            G_DBUS_CONNECTION(source), nullptr, result, &error));
        GuardClient* client = ticket->link->client;
        if (client == nullptr) {
            return;
        }
        if (ticket->generation != client->generation_) {
            // Given up while in flight (unregister(), or a stale "vanished" while the guard was
            // there): a registration the guard made all the same is ended, never left behind.
            const Result<std::string> id =
                answer ? parse_register_answer(answer.get()) : Result<std::string>::err(Error{""});
            if (id && ticket->departures == client->departures_) {
                client->send(call_of(GuardMethod::Unregister, id.value()));
            }
            return;
        }
        client->registering_ = false;
        Result<std::string> id = answer ? parse_register_answer(answer.get())
                                        : Result<std::string>::err(Error{kGuardNoAnswerReason});
        if (!id) {
            g_autofree char* remote = answer ? nullptr : g_dbus_error_get_remote_error(error);
            const bool refused =
                answer || (remote != nullptr && remote == std::string_view(kGuardRefusedError));
            return client->registration_failed(refused,
                                               answer ? id.error().message : reason_of(error));
        }
        client->take_registration(std::move(id).value());
    }

    static void answered(GObject* source, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ticket> ticket(static_cast<Ticket*>(data));
        g_autoptr(GError) error = nullptr;
        const GuardVariant answer(
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error));
        GuardClient* client = ticket->link->client;
        if (client == nullptr || answer || ticket->digits.empty() ||
            ticket->generation != client->generation_) {
            return;
        }
        // A container the guard refused: it is not watching it.
        const auto refused = client->events_.refused; // the client may go inside the event
        if (client->containers_.erase(ticket->digits) != 0 && refused) {
            refused(ticket->digits, reason_of(error));
        }
    }
};

GuardGoneAction guard_gone_action(std::int64_t ms_since_lost, bool any_open) {
    return any_open && ms_since_lost >= kGuardGoneMs ? GuardGoneAction::LockAll
                                                     : GuardGoneAction::Wait;
}

GuardIde guard_ide_from_environment(const GuardLookup& lookup) {
    const auto variable = [&lookup](const char* name) {
        const char* value = lookup(name);
        return std::string(value != nullptr ? value : "");
    };
    GuardIde ide;
    add_own_facts(ide);
    ide.version = vermilion::program_version();
    ide.display = variable("DISPLAY");
    ide.wayland_display = variable("WAYLAND_DISPLAY");
    ide.session_type = variable("XDG_SESSION_TYPE");
    ide.desktop = variable("XDG_CURRENT_DESKTOP");
    return ide;
}

GuardClient::GuardClient(GDBusConnection* connection, GuardIde ide, GuardClientEvents events,
                         GuardClock clock)
    : connection_(G_DBUS_CONNECTION(g_object_ref(connection))), ide_(std::move(ide)),
      events_(std::move(events)),
      clock_(clock ? std::move(clock) : GuardClock(g_get_monotonic_time)),
      link_(std::make_shared<Link>(Link{this})), cancellable_(g_cancellable_new()) {
    subscription_ = g_dbus_connection_signal_subscribe(
        connection_, kGuardBusName, kGuardInterface, nullptr, kGuardObjectPath, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, Callbacks::signalled, new Ticket{link_, 0, {}},
        Callbacks::free_ticket);
    watch_ = g_bus_watch_name_on_connection(
        connection_, kGuardBusName, G_BUS_NAME_WATCHER_FLAGS_NONE, Callbacks::appeared,
        Callbacks::vanished, new Ticket{link_, 0, {}}, Callbacks::free_ticket);
}

GuardClient::~GuardClient() {
    link_->client = nullptr;
    g_cancellable_cancel(cancellable_);
    g_bus_unwatch_name(watch_);
    g_dbus_connection_signal_unsubscribe(connection_, subscription_);
    g_object_unref(cancellable_);
    g_object_unref(connection_);
}

Status GuardClient::ping(int timeout_ms) {
    g_autoptr(GError) error = nullptr;
    const GuardVariant answer(g_dbus_connection_call_sync(
        connection_, kGuardBusName, kGuardObjectPath, kGuardInterface,
        guard_method_name(GuardMethod::Ping), nullptr, G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE, std::min(timeout_ms, kGuardPingMostMs), nullptr, &error));
    if (!answer) {
        const bool gone = g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) ||
                          g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER);
        return Status::err(Error{gone ? kGuardNotRunningReason : kGuardNoAnswerReason});
    }
    const Result<std::uint32_t> version = parse_ping_answer(answer.get());
    if (!version || version.value() != kGuardProtocolVersion) {
        return Status::err(Error{kGuardVersionReason});
    }
    GuardIde own = ide_;
    add_own_facts(own);
    if (const Status checked = check_guard_ide(own); !checked) {
        refusal_ = kGuardRefusedIdeWords + checked.error().message;
        return Status::err(Error{refusal_});
    }
    wanted_ = true;
    register_now();
    return ok_status();
}

void GuardClient::register_now() {
    if (!wanted_ || registering_ || !id_.empty()) {
        return;
    }
    Result<CrashPipe> pipe = make_crash_pipe();
    const GuardFd executable(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
    if (!pipe || executable.get() < 0) {
        return;
    }
    g_autoptr(GUnixFDList) fds = g_unix_fd_list_new();
    if (g_unix_fd_list_append(fds, pipe.value().read_fd(), nullptr) < 0 ||
        g_unix_fd_list_append(fds, executable.get(), nullptr) < 0) {
        return;
    }
    pipe.value().close_read(); // the list holds the copy that goes to the guard
    GuardCall call = call_of(GuardMethod::Register, {});
    call.ide = ide_;
    add_own_facts(call.ide);
    call.ide.maps = own_maps();
    const GuardVariant arguments = guard_call_arguments(call);
    pending_.emplace(std::move(pipe).value());
    registering_ = true;
    g_dbus_connection_call_with_unix_fd_list(
        connection_, kGuardBusName, kGuardObjectPath, kGuardInterface,
        guard_method_name(GuardMethod::Register), arguments.get(), G_VARIANT_TYPE("(s)"),
        G_DBUS_CALL_FLAGS_NONE, -1, fds, cancellable_, Callbacks::registered,
        new Ticket{link_, ++generation_, {}, departures_});
}

void GuardClient::take_registration(std::string id) {
    id_ = std::move(id);
    lost_told_ = false;
    refusal_.clear();
    // The pipe before stays open until the handler has the new one, here or in a client that
    // goes inside the event.
    const std::optional<CrashPipe> before = std::exchange(pipe_, std::move(pending_));
    pending_.reset();
    for (const auto& [digits, container] : containers_) {
        GuardCall call = call_of(GuardMethod::ContainerOpened, id_);
        call.container = container;
        send(call, digits);
    }
    if (work_) {
        set_work(true);
    }
    // Each event is a copy, and the link says whether the client survived it.
    const std::shared_ptr<Link> link = link_;
    const auto crash_pipe = events_.crash_pipe;
    if (crash_pipe) {
        crash_pipe(pipe_->write_fd());
    }
    const auto registered = link->client != nullptr ? events_.registered : nullptr;
    if (registered) {
        registered();
    }
}

void GuardClient::registration_failed(bool refused, const std::string& reason) {
    pending_.reset();
    if (!refused) {
        return lost(false); // no guard answered: as if it had gone
    }
    refusal_ = kGuardRefusedIdeWords + reason;
    // The guard will not watch what was kept for the registration: each is refused, and forgotten.
    const std::map<std::string, GuardContainer> kept = std::exchange(containers_, {});
    const auto refused_event = events_.refused; // the client may go inside the event
    for (const auto& [digits, container] : kept) {
        if (refused_event) {
            refused_event(digits, reason);
        }
    }
}

void GuardClient::lost(bool was_registered) {
    if (lost_told_ || (!was_registered && containers_.empty())) {
        return;
    }
    lost_told_ = true;
    const auto guard_lost = events_.guard_lost; // the client may go inside the event
    if (guard_lost) {
        guard_lost();
    }
}

void GuardClient::on_vanished() {
    ++generation_;
    departures_ += present_ ? 1 : 0; // the first answer of the watch may say "vanished" late
    present_ = false;
    const bool was_registered = !id_.empty();
    const bool was_registering = registering_;
    registering_ = false;
    pending_.reset();
    id_.clear();
    last_activity_us_.reset();
    if (was_registered || was_registering) {
        lost(was_registered);
    }
}

void GuardClient::on_signal(const char* name, GVariant* arguments) {
    const Result<GuardSignal> parsed = parse_guard_signal(name, arguments);
    if (!parsed || id_.empty() || parsed.value().id != id_) {
        return;
    }
    const GuardSignal& signal = parsed.value();
    const GuardClientEvents on = events_; // a copy: the client may go inside the event
    if (signal.kind == GuardSignalKind::Countdown && on.countdown) {
        on.countdown(signal.seconds, signal.programs);
    } else if (signal.kind == GuardSignalKind::CountdownCancelled && on.countdown_cancelled) {
        on.countdown_cancelled();
    } else if (signal.kind == GuardSignalKind::LockNow && on.lock_now) {
        on.lock_now(signal.reason, signal.serial);
    } else if (signal.kind == GuardSignalKind::Locked && on.locked) {
        on.locked(signal.digits, signal.locked, signal.message);
    } else if (signal.kind == GuardSignalKind::Cover && on.cover) {
        on.cover();
    }
}

void GuardClient::send(const GuardCall& call, const std::string& digits) {
    const GuardVariant arguments = guard_call_arguments(call);
    g_dbus_connection_call(connection_, kGuardBusName, kGuardObjectPath, kGuardInterface,
                           guard_method_name(call.method), arguments.get(), G_VARIANT_TYPE_UNIT,
                           G_DBUS_CALL_FLAGS_NONE, -1, cancellable_, Callbacks::answered,
                           new Ticket{link_, generation_, digits});
}

Status GuardClient::container_opened(const GuardContainer& container) {
    Status checked = check_guard_container(container);
    if (!checked) {
        return checked;
    }
    if (id_.empty() && !registering_) {
        return Status::err(Error{refusal_.empty() ? kGuardNotRunningReason : refusal_});
    }
    containers_[container.digits] = container;
    if (!id_.empty()) {
        GuardCall call = call_of(GuardMethod::ContainerOpened, id_);
        call.container = container;
        send(call, container.digits);
    }
    return ok_status();
}

void GuardClient::container_closed(const std::string& digits) {
    containers_.erase(digits);
    if (!id_.empty()) {
        GuardCall call = call_of(GuardMethod::ContainerClosed, id_);
        call.digits = digits;
        send(call);
    }
}

void GuardClient::activity() {
    const std::int64_t now = clock_();
    if (id_.empty() || (last_activity_us_ &&
                        now - *last_activity_us_ < std::int64_t{kGuardActivityIntervalMs} * 1000)) {
        return;
    }
    last_activity_us_ = now;
    send(call_of(GuardMethod::Activity, id_));
}

void GuardClient::set_work(bool running) {
    work_ = running;
    if (!id_.empty()) {
        GuardCall call = call_of(GuardMethod::SetWork, id_);
        call.running = running;
        send(call);
    }
}

void GuardClient::answer(std::uint32_t serial) {
    if (!id_.empty()) {
        GuardCall call = call_of(GuardMethod::Answer, id_);
        call.serial = serial;
        send(call);
    }
}

void GuardClient::unregister() {
    if (!id_.empty()) {
        send(call_of(GuardMethod::Unregister, id_));
    }
    id_.clear();
    containers_.clear();
    work_ = false;
    wanted_ = false;
    registering_ = false;
    lost_told_ = false;
    pending_.reset();
    ++generation_;
}

} // namespace madder
