// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What a Wayland display may push into the guard: the descriptors it sends, which the Wayland
// idle source never asks for, and libwayland's log lines, which a display can make without end.

#pragma once

#include <cstdint>

namespace vermilion {

// The most descriptors a display may send the Wayland idle source before it is stopped. None of
// the source's objects is ever sent one (the events of ext-idle-notify-v1, wl_seat, wl_registry,
// wl_callback and wl_display carry none), and libwayland keeps each one until the display is
// closed (up to about a thousand per connection), so they would use up the guard's descriptors.
inline constexpr int kWaylandMostDescriptors = 32;

// How many descriptors the next read of the Wayland socket `fd` takes, seen without taking its
// data (recvmsg with MSG_PEEK, never waiting). The copies the look makes are closed on a worker,
// since closing a file of a stalled FUSE mount waits. More than kWaylandMostDescriptors when they
// do not fit in the look (MSG_CTRUNC); 0 when nothing has come.
int peek_wayland_descriptors(int fd);

// The most lines of libwayland's log written to the guard's log in a minute.
inline constexpr int kWaylandLogLines = 10;

// The minute of the log's limit: when it began and how many lines it has had.
struct WaylandLogWindow {
    bool begun = false;
    std::int64_t start_us = 0;
    int lines = 0;
};

// Whether a line at `now_us` (monotonic clock) is written: at most kWaylandLogLines in a minute
// from the first line of that minute; `window` is updated. Pure.
bool wayland_log_allowed(WaylandLogWindow& window, std::int64_t now_us);

// Sets libwayland-client's log (one for the whole process) to a quiet one: its lines go to the
// guard's log (g_message) within wayland_log_allowed(), the rest are dropped. Safe to call more
// than once and from any thread.
void quiet_wayland_log();

} // namespace vermilion
