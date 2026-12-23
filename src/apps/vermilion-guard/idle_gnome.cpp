// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The GNOME idle source: GetIdletime once for the first last input, then a user-active watch set
// again after each firing; a failed call, or Mutter's name leaving, turned into a refusal or a
// stop.

#include "apps/vermilion-guard/idle_gnome.h"

#include <gio/gio.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace vermilion {

namespace {

constexpr const char* kNoAnswerReason = "GNOME's idle monitor did not answer";
constexpr const char* kStoppedReason = "GNOME's idle monitor stopped answering";

// The longest idle time counted, in milliseconds (about 35,000 years): times in microseconds stay
// far from overflowing.
constexpr std::uint64_t kLongestIdleMs = std::uint64_t{1} << 50;

// Removes Mutter's watch `watch` (none when 0), not waiting for the answer.
void remove_watch(GDBusConnection* bus, std::uint32_t watch) {
    if (watch != 0) {
        g_dbus_connection_call(bus, kMutterIdleName, kMutterIdlePath, kMutterIdleInterface,
                               "RemoveWatch", g_variant_new("(u)", watch), nullptr,
                               G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, nullptr, nullptr, nullptr);
    }
}

GSource* attached(GSource* source) {
    g_source_attach(source, g_main_context_get_thread_default());
    return source;
}

void drop(GSource*& source) {
    if (source != nullptr) {
        g_source_destroy(source);
        g_source_unref(source);
        source = nullptr;
    }
}

} // namespace

struct GnomeIdleSource::Link {
    GnomeIdleSource* source = nullptr;
};

// One call to Mutter: the source it answers, which method, and when it was asked.
struct GnomeIdleSource::Ask {
    std::shared_ptr<Link> link;
    bool watch = false; // AddUserActiveWatch, else GetIdletime
    std::int64_t asked_us = 0;
};

struct GnomeIdleSource::Callbacks {
    static GnomeIdleSource* source_of(gpointer link) { return static_cast<Link*>(link)->source; }

    static void answered(GObject* bus, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Ask> ask(static_cast<Ask*>(data));
        g_autoptr(GVariant) reply =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, nullptr);
        GnomeIdleSource* source = ask->link->source;
        guint32 watch = 0;
        guint64 idle_ms = 0;
        if (reply != nullptr) { // its type was checked by GDBus
            ask->watch ? g_variant_get(reply, "(u)", &watch)
                       : g_variant_get(reply, "(t)", &idle_ms);
        }
        if (source == nullptr) { // gone: a watch set meanwhile is removed
            remove_watch(G_DBUS_CONNECTION(bus), watch);
            return;
        }
        if (ask->watch) {
            source->watch_set(reply != nullptr ? std::optional<std::uint32_t>(watch)
                                               : std::nullopt);
        } else {
            source->idle_time(ask->asked_us, reply != nullptr
                                                 ? std::optional<std::uint64_t>(idle_ms)
                                                 : std::nullopt);
        }
    }

    static void watch_fired(GDBusConnection*, const char*, const char*, const char*, const char*,
                            GVariant* arguments, gpointer link) {
        guint32 watch = 0;
        if (GnomeIdleSource* source = source_of(link);
            source != nullptr && g_variant_is_of_type(arguments, G_VARIANT_TYPE("(u)"))) {
            g_variant_get(arguments, "(u)", &watch);
            source->fired(watch);
        }
    }

    static void vanished(GDBusConnection*, const char*, gpointer link) {
        if (GnomeIdleSource* source = source_of(link)) {
            source->end(true, kStoppedReason);
        }
    }

    static gboolean watch_again(gpointer link) {
        if (GnomeIdleSource* source = source_of(link)) {
            drop(source->timer_);
            source->ask("AddUserActiveWatch");
        }
        return G_SOURCE_REMOVE;
    }
};

GnomeIdleSource::GnomeIdleSource(GDBusConnection* bus, int gap_ms, int answer_ms)
    : bus_(G_DBUS_CONNECTION(g_object_ref(bus))), gap_ms_(gap_ms), answer_ms_(answer_ms),
      cancellable_(g_cancellable_new()), link_(std::make_shared<Link>()) {
    link_->source = this;
}

GnomeIdleSource::~GnomeIdleSource() {
    link_->source = nullptr;
    g_cancellable_cancel(cancellable_);
    g_object_unref(cancellable_);
    drop(timer_);
    if (subscription_ != 0) {
        g_dbus_connection_signal_unsubscribe(bus_, subscription_);
    }
    if (name_watch_ != 0) {
        g_bus_unwatch_name(name_watch_);
    }
    remove_watch(bus_, watch_);
    g_object_unref(bus_);
}

void GnomeIdleSource::start(IdleSourceEvents events) {
    events_ = std::move(events);
    // The link lives as long as the source: the subscription goes in the destructor.
    subscription_ = g_dbus_connection_signal_subscribe(
        bus_, kMutterIdleName, kMutterIdleInterface, "WatchFired", kMutterIdlePath, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, Callbacks::watch_fired, link_.get(), nullptr);
    ask("GetIdletime");
}

std::int64_t GnomeIdleSource::last_input_us(std::int64_t /*now_us*/) const {
    return last_input_us_;
}

void GnomeIdleSource::ask(const char* method) {
    const bool watch = std::string_view(method) == "AddUserActiveWatch";
    Ask* ask = std::make_unique<Ask>(Ask{link_, watch, g_get_monotonic_time()}).release();
    // A watch's call is not cancelled with the source: its answer removes the watch then.
    g_dbus_connection_call(bus_, kMutterIdleName, kMutterIdlePath, kMutterIdleInterface, method,
                           nullptr, G_VARIANT_TYPE(watch ? "(u)" : "(t)"),
                           G_DBUS_CALL_FLAGS_NO_AUTO_START, answer_ms_,
                           watch ? nullptr : cancellable_, Callbacks::answered, ask);
}

void GnomeIdleSource::idle_time(std::int64_t asked_us, std::optional<std::uint64_t> idle_ms) {
    if (!idle_ms) {
        return end(false, kNoAnswerReason);
    }
    last_input_us_ =
        asked_us - static_cast<std::int64_t>(std::min(*idle_ms, kLongestIdleMs)) * 1000;
    ask("AddUserActiveWatch");
}

void GnomeIdleSource::watch_set(std::optional<std::uint32_t> watch) {
    if (!watch && working_ && misses_ < kGnomeRetries) {
        ++misses_; // asked again `gap_ms` later, while the last input stays
        timer_ = attached(g_timeout_source_new(static_cast<guint>(gap_ms_)));
        g_source_set_callback(timer_, Callbacks::watch_again, link_.get(), nullptr);
        return;
    }
    if (!watch) {
        return end(working_, working_ ? kStoppedReason : kNoAnswerReason);
    }
    misses_ = 0;
    watch_ = *watch;
    if (working_) {
        return;
    }
    working_ = true;
    name_watch_ =
        g_bus_watch_name_on_connection(bus_, kMutterIdleName, G_BUS_NAME_WATCHER_FLAGS_NONE,
                                       nullptr, Callbacks::vanished, link_.get(), nullptr);
    const auto started = std::move(events_.started);
    if (started) {
        started(ok_status()); // last: it may destroy the source
    }
}

void GnomeIdleSource::fired(std::uint32_t watch) {
    if (!working_ || watch == 0 || watch != watch_) {
        return; // another source's watch, or one already counted
    }
    watch_ = 0; // Mutter has ended it
    last_input_us_ = std::max(last_input_us_, g_get_monotonic_time());
    timer_ = attached(g_timeout_source_new(static_cast<guint>(gap_ms_)));
    g_source_set_callback(timer_, Callbacks::watch_again, link_.get(), nullptr);
}

void GnomeIdleSource::end(bool started, const char* reason) {
    if (started && !working_) {
        return; // stopped already
    }
    working_ = false;
    drop(timer_);
    const auto told = started ? std::move(events_.stopped) : nullptr;
    const auto refused = started ? nullptr : std::move(events_.started);
    if (told) {
        told(reason); // last: it may destroy the source
    } else if (refused) {
        refused(Status::err(Error{reason}));
    }
}

} // namespace vermilion
