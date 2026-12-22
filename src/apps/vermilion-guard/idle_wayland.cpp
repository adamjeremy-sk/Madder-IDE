// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Wayland idle source: the connection and its round trip on a worker, the input-only notice
// asked for on the main loop, its notices and the answers to its syncs read there into the idle
// state, and a removed seat or a silent compositor turned into a stop.

#include "apps/vermilion-guard/idle_wayland.h"

#include <glib-unix.h>
#include <glib.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#include <utility>

#include <wayland-client.h>

#include "apps/vermilion-guard/wayland_limits.h"
#include "ext-idle-notify-v1-client-protocol.h"

namespace vermilion {

namespace {

constexpr const char* kLostReason = "The Wayland display closed its connection";
constexpr const char* kLateReason = "The IDE's Wayland display did not answer in time";
constexpr const char* kSilentReason = "The Wayland display stopped answering";
constexpr const char* kRemovedReason = "The Wayland display removed its seat or its idle notice";
constexpr const char* kDescriptorsReason =
    "The Wayland display sent descriptors that the guard never asks for";
constexpr std::uint32_t kNotifierVersion = 2; // the first with the input-only notice

// The globals the round trip tells, on the worker, and then whether one of the two the source
// binds was removed, on the main loop.
struct Globals {
    std::uint32_t notifier_name = 0; // 0 when not offered
    std::uint32_t notifier_version = 0;
    std::uint32_t seat_name = 0;
    bool done = false;
    bool removed = false;
};

// What the worker made: the connection, its registry (kept to hear of a removed global) and the
// two objects bound on it.
struct Bound {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    std::unique_ptr<Globals> globals; // the registry's listener's
    ext_idle_notifier_v1* notifier = nullptr;
    wl_seat* seat = nullptr;
};

void close_bound(void* handle) {
    const std::unique_ptr<Bound> bound(static_cast<Bound*>(handle));
    ext_idle_notifier_v1_destroy(bound->notifier);
    wl_seat_destroy(bound->seat);
    wl_registry_destroy(bound->registry);
    wl_display_flush(bound->display); // never waits: the socket does not block
    wl_display_disconnect(bound->display);
}

void on_global(void* data, wl_registry* /*registry*/, std::uint32_t name, const char* interface,
               std::uint32_t version) {
    auto* globals = static_cast<Globals*>(data);
    if (globals->notifier_name == 0 &&
        std::strcmp(interface, ext_idle_notifier_v1_interface.name) == 0) {
        globals->notifier_name = name;
        globals->notifier_version = version;
    } else if (globals->seat_name == 0 && std::strcmp(interface, wl_seat_interface.name) == 0) {
        globals->seat_name = name;
    }
}

void on_global_remove(void* data, wl_registry* /*registry*/, std::uint32_t name) {
    auto* globals = static_cast<Globals*>(data);
    globals->removed =
        globals->removed || name == globals->seat_name || name == globals->notifier_name;
}

void on_done(void* data, wl_callback* /*callback*/, std::uint32_t /*serial*/) {
    static_cast<Globals*>(data)->done = true;
}

// Reads `display` until the round trip has answered, waiting at most until `deadline_us`; why
// not, or null when it answered.
const char* round_trip(wl_display* display, const Globals& globals, std::int64_t deadline_us) {
    while (!globals.done) {
        if (wl_display_prepare_read(display) != 0) {
            if (wl_display_dispatch_pending(display) < 0) {
                return kLostReason;
            }
            continue;
        }
        wl_display_flush(display);
        const std::int64_t left_ms = (deadline_us - g_get_monotonic_time()) / 1000;
        pollfd wait{wl_display_get_fd(display), POLLIN, 0};
        const int ready = left_ms > 0 ? ::poll(&wait, 1, static_cast<int>(left_ms)) : 0;
        if (ready <= 0) {
            wl_display_cancel_read(display);
            if (ready < 0 && errno == EINTR) {
                continue;
            }
            return ready == 0 ? kLateReason : kLostReason;
        }
        if (wl_display_read_events(display) < 0 || wl_display_dispatch_pending(display) < 0) {
            return kLostReason;
        }
    }
    return nullptr;
}

// Takes `source` out of the main loop, if it is in it.
void drop(GSource*& source) {
    if (source != nullptr) {
        g_source_destroy(source);
        g_source_unref(source);
        source = nullptr;
    }
}

GSource* attached(GSource* source) {
    g_source_attach(source, g_main_context_get_thread_default());
    return source;
}

// Why the globals do not serve, or null when they do.
const char* unusable(const Globals& globals) {
    if (globals.notifier_name == 0) {
        return "The Wayland display offers no idle notice";
    }
    if (globals.notifier_version < kNotifierVersion) {
        return "The Wayland display offers only version 1 of the idle notice, which idle "
               "inhibitors such as a video player hold back";
    }
    return globals.seat_name == 0 ? "The Wayland display has no seat" : nullptr;
}

// A connected socket to `path` that does not block, or -1.
int connect_socket(const std::string& path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd >= 0 &&
        ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0) {
        ::close(fd); // not blocking: a full backlog fails at once instead of waiting
        return -1;
    }
    return fd;
}

// On a worker thread: the display at `path` connected, its globals learnt within `limit_ms`, and
// the notifier and the first seat bound.
OpenedHandle open_display(const std::string& path, int limit_ms) {
    const std::int64_t deadline_us = g_get_monotonic_time() + std::int64_t{limit_ms} * 1000;
    if (path.empty() || path.size() >= sizeof(sockaddr_un::sun_path)) {
        return {nullptr, 0, "The IDE's Wayland display has no usable socket name"};
    }
    const int fd = connect_socket(path);
    wl_display* display = fd < 0 ? nullptr : wl_display_connect_to_fd(fd); // owns fd, even failing
    if (display == nullptr) {
        return {nullptr, 0, "Could not connect to the IDE's Wayland display"};
    }
    static const wl_registry_listener registry_listener = {on_global, on_global_remove};
    static const wl_callback_listener done_listener = {on_done};
    auto bound = std::make_unique<Bound>();
    bound->display = display;
    bound->globals = std::make_unique<Globals>();
    const Globals& globals = *bound->globals;
    bound->registry = wl_display_get_registry(display);
    wl_registry_add_listener(bound->registry, &registry_listener, bound->globals.get());
    wl_callback* sync = wl_display_sync(display);
    wl_callback_add_listener(sync, &done_listener, bound->globals.get());
    const char* refusal = round_trip(display, globals, deadline_us);
    wl_callback_destroy(sync);
    refusal = refusal != nullptr ? refusal : unusable(globals);
    if (refusal != nullptr) {
        wl_registry_destroy(bound->registry);
        wl_display_disconnect(display);
        return {nullptr, 0, refusal};
    }
    bound->notifier = static_cast<ext_idle_notifier_v1*>(wl_registry_bind(
        bound->registry, globals.notifier_name, &ext_idle_notifier_v1_interface, kNotifierVersion));
    bound->seat = static_cast<wl_seat*>(
        wl_registry_bind(bound->registry, globals.seat_name, &wl_seat_interface, 1));
    return {bound.release(), 0, {}};
}

} // namespace

bool is_local_wayland_display(const std::string& display) {
    return !display.empty() && (display[0] == '/' || display.find('/') == std::string::npos);
}

WaylandIdleState wayland_start_state(std::int64_t asked_us) {
    return WaylandIdleState{false, asked_us - kWaylandIdleUs, asked_us};
}

WaylandIdleState next_wayland_state(const WaylandIdleState& state, WaylandNotice notice,
                                    std::int64_t at_us) {
    WaylandIdleState next = state;
    next.answered_us = std::max(state.answered_us, at_us);
    if (notice == WaylandNotice::Idled) {
        next.idle = true;
        next.last_input_us = std::max(state.last_input_us, at_us - kWaylandIdleUs);
    } else if (notice == WaylandNotice::Resumed) {
        next.idle = false;
        next.last_input_us = std::max(state.last_input_us, at_us);
    }
    return next;
}

std::int64_t wayland_last_input_us(const WaylandIdleState& state, std::int64_t now_us) {
    return state.idle ? state.last_input_us
                      : std::max(state.last_input_us,
                                 std::min(now_us, state.answered_us) - kWaylandIdleUs);
}

// The notices only change the state: the owner hears nothing from inside libwayland's dispatch,
// since it may destroy the source, and with it the display that is dispatching.
struct WaylandIdleSource::Callbacks {
    static void idled(void* data, ext_idle_notification_v1* /*notification*/) {
        auto* self = static_cast<WaylandIdleSource*>(data);
        self->state_ =
            next_wayland_state(self->state_, WaylandNotice::Idled, g_get_monotonic_time());
    }

    static void resumed(void* data, ext_idle_notification_v1* /*notification*/) {
        auto* self = static_cast<WaylandIdleSource*>(data);
        self->state_ =
            next_wayland_state(self->state_, WaylandNotice::Resumed, g_get_monotonic_time());
    }

    static void answered(void* data, wl_callback* /*callback*/, std::uint32_t /*serial*/) {
        auto* self = static_cast<WaylandIdleSource*>(data);
        wl_callback_destroy(self->sync_);
        self->sync_ = nullptr;
        drop(self->late_);
        self->state_ =
            next_wayland_state(self->state_, WaylandNotice::Answered, g_get_monotonic_time());
    }

    static gboolean readable(gint /*fd*/, GIOCondition condition, gpointer data) {
        static_cast<WaylandIdleSource*>(data)->read_connection((condition & G_IO_ERR) != 0);
        return G_SOURCE_CONTINUE; // a lost connection has destroyed this watch already
    }

    static gboolean sync_due(gpointer data) {
        static_cast<WaylandIdleSource*>(data)->ask_answer();
        return G_SOURCE_CONTINUE;
    }

    static gboolean answer_late(gpointer data) {
        static_cast<WaylandIdleSource*>(data)->stop(kSilentReason);
        return G_SOURCE_CONTINUE; // the stop has destroyed this timer already
    }
};

WaylandIdleSource::WaylandIdleSource(std::string display, std::string runtime_dir, int limit_ms,
                                     int sync_ms, int answer_ms)
    : display_name_(std::move(display)), runtime_dir_(std::move(runtime_dir)), limit_ms_(limit_ms),
      sync_ms_(sync_ms), answer_ms_(answer_ms) {}

WaylandIdleSource::~WaylandIdleSource() {
    drop(watch_);
    drop(syncing_);
    drop(late_);
    if (sync_ != nullptr) {
        wl_callback_destroy(sync_);
    }
    if (display_ != nullptr) {
        ext_idle_notification_v1_destroy(notification_);
        close_bound(bound_);
    }
}

void WaylandIdleSource::start(IdleSourceEvents events) {
    quiet_wayland_log();
    events_ = std::move(events);
    const bool local = is_local_wayland_display(display_name_);
    std::string path = display_name_;
    if (local && display_name_[0] != '/') {
        path = runtime_dir_.empty() ? std::string() : runtime_dir_ + "/" + display_name_;
    }
    const int limit_ms = limit_ms_;
    opening_.start(
        [local, path, limit_ms]() -> OpenedHandle {
            if (!local) {
                return {nullptr, 0,
                        "The IDE's Wayland display is neither a socket name nor an absolute path"};
            }
            return open_display(path, limit_ms);
        },
        close_bound, limit_ms_, kLateReason,
        [this](const OpenedHandle& opened) { this->opened(opened); });
}

std::int64_t WaylandIdleSource::last_input_us(std::int64_t now_us) const {
    return wayland_last_input_us(state_, now_us);
}

void WaylandIdleSource::opened(const OpenedHandle& opened) {
    if (opened.handle != nullptr) {
        auto* bound = static_cast<Bound*>(opened.handle);
        bound_ = bound;
        display_ = bound->display;
        static const ext_idle_notification_v1_listener notice_listener = {Callbacks::idled,
                                                                          Callbacks::resumed};
        notification_ = ext_idle_notifier_v1_get_input_idle_notification(
            bound->notifier, static_cast<std::uint32_t>(kWaylandIdleUs / 1000), bound->seat);
        ext_idle_notification_v1_add_listener(notification_, &notice_listener, this);
        state_ = wayland_start_state(g_get_monotonic_time());
        wl_display_flush(display_);
        watch_ = g_unix_fd_source_new(wl_display_get_fd(display_),
                                      static_cast<GIOCondition>(G_IO_IN | G_IO_HUP | G_IO_ERR));
        g_source_set_callback(watch_, G_SOURCE_FUNC(Callbacks::readable), this, nullptr);
        g_source_attach(watch_, g_main_context_get_thread_default());
        syncing_ = attached(g_timeout_source_new(static_cast<guint>(sync_ms_)));
        g_source_set_callback(syncing_, Callbacks::sync_due, this, nullptr);
        working_ = true;
    }
    const Status status = working_ ? ok_status() : Status::err(Error{opened.refusal});
    const auto started = std::move(events_.started);
    if (started) {
        started(status); // last: it may destroy the source
    }
}

void WaylandIdleSource::read_connection(bool failed) {
    if (!failed) {
        received_ += peek_wayland_descriptors(wl_display_get_fd(display_));
        if (received_ > kWaylandMostDescriptors) {
            stop(kDescriptorsReason);
            return;
        }
    }
    while (!failed && wl_display_prepare_read(display_) != 0) {
        failed = wl_display_dispatch_pending(display_) < 0; // events already queued go first
    }
    if (!failed) {
        failed = wl_display_read_events(display_) < 0 || // reads what has come, without waiting
                 wl_display_dispatch_pending(display_) < 0 || wl_display_get_error(display_) != 0;
    }
    if (!failed && !static_cast<Bound*>(bound_)->globals->removed) {
        wl_display_flush(display_);
        return;
    }
    stop(failed ? kLostReason : kRemovedReason);
}

void WaylandIdleSource::ask_answer() {
    if (sync_ != nullptr) {
        return; // the one before is still out: its own time ends it
    }
    static const wl_callback_listener answer_listener = {Callbacks::answered};
    sync_ = wl_display_sync(display_);
    wl_callback_add_listener(sync_, &answer_listener, this);
    wl_display_flush(display_);
    late_ = attached(g_timeout_source_new(static_cast<guint>(answer_ms_)));
    g_source_set_callback(late_, Callbacks::answer_late, this, nullptr);
}

void WaylandIdleSource::stop(const char* reason) {
    drop(watch_);
    drop(syncing_);
    drop(late_);
    working_ = false;
    const auto stopped = std::move(events_.stopped);
    if (stopped) {
        stopped(reason); // last: it may destroy the source
    }
}

} // namespace vermilion
