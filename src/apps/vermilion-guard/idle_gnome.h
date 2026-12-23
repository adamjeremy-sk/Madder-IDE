// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The idle source of GNOME: Mutter's idle monitor on the session bus, its idle time read once at
// the start and its user-active watch, which fires only for the person's input, after that.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>

#include "apps/vermilion-guard/idle_source.h"

typedef struct _GCancellable GCancellable;
typedef struct _GDBusConnection GDBusConnection;
typedef struct _GSource GSource;

namespace vermilion {

// Mutter's idle monitor of the whole session (gnome-shell serves it).
inline constexpr const char* kMutterIdleName = "org.gnome.Mutter.IdleMonitor";
inline constexpr const char* kMutterIdlePath = "/org/gnome/Mutter/IdleMonitor/Core";
inline constexpr const char* kMutterIdleInterface = "org.gnome.Mutter.IdleMonitor";

inline constexpr int kGnomeAnswerMs = 5000; // how long one answer may take
// The least time between one user-active watch firing and the next one asked for, so a person
// typing gives at most one firing a second.
inline constexpr int kGnomeWatchGapMs = 1000;
// How many times a watch that Mutter did not set (an error, or no answer in time) is asked for
// again, `gap_ms` apart, before a working source stops.
inline constexpr int kGnomeRetries = 2;

// The idle source of a GNOME session, on Mutter's idle monitor on the session bus. GetIdletime
// (milliseconds since the last input) is asked once, at the start, for the first last input; after
// that the last input moves only when a user-active watch fires (AddUserActiveWatch, asked again
// `gap_ms` after each firing, since Mutter ends the watch when it fires): Mutter fires it only for
// the person's input, while its idle time also goes back to zero at every change of gnome-session's
// inhibitors (a file copy, a music player, a video), which would hold the lock off for ever.
// Never AddIdleWatch: its watches obey idle inhibitors. Calls never wait on the main loop, each is
// allowed `answer_ms`. It starts once its watch is set, and is refused when either call fails or
// does not come in time (Mutter's name held by a program that never replies). After that it stops
// when Mutter's name leaves the bus or changes owner (gnome-shell gone or restarted, which drops
// the watch), or when a watch cannot be set again after kGnomeRetries more tries. A gnome-shell
// that hangs fires nothing: the last input stays, so the lock comes sooner, never later. Its watch
// is removed when it goes.
class GnomeIdleSource final : public IdleSource {
public:
    // `bus` is the session bus, which the source keeps a reference to; the tests shorten the
    // two times, `gap_ms` and `answer_ms`.
    explicit GnomeIdleSource(GDBusConnection* bus, int gap_ms = kGnomeWatchGapMs,
                             int answer_ms = kGnomeAnswerMs);
    ~GnomeIdleSource() override;
    GnomeIdleSource(const GnomeIdleSource&) = delete;
    GnomeIdleSource& operator=(const GnomeIdleSource&) = delete;

    IdleKind kind() const override { return IdleKind::Gnome; }
    void start(IdleSourceEvents events) override;
    bool working() const override { return working_; }
    std::int64_t last_input_us(std::int64_t now_us) const override;

private:
    struct Link;
    struct Ask;
    struct Callbacks;
    friend struct Callbacks;

    void ask(const char* method);
    void idle_time(std::int64_t asked_us, std::optional<std::uint64_t> idle_ms);
    void watch_set(std::optional<std::uint32_t> watch);
    void fired(std::uint32_t watch);
    void end(bool started, const char* reason);

    GDBusConnection* bus_ = nullptr;
    int gap_ms_ = kGnomeWatchGapMs;
    int answer_ms_ = kGnomeAnswerMs;
    GCancellable* cancellable_ = nullptr; // cancelled when the source goes
    GSource* timer_ = nullptr;            // the next watch, after a firing
    unsigned subscription_ = 0;           // WatchFired
    unsigned name_watch_ = 0;             // Mutter's name, once started
    std::shared_ptr<Link> link_; // the answers reach the source through it; cut when it goes
    IdleSourceEvents events_;
    std::uint32_t watch_ = 0; // the user-active watch set, 0 when none
    int misses_ = 0;          // watches not set in a row
    bool working_ = false;
    std::int64_t last_input_us_ = 0;
};

} // namespace vermilion
