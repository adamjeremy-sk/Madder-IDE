// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What a Wayland display may push into the guard: how much one read takes, the descriptors it
// sends, which the Wayland idle source never asks for, and libwayland's log lines, which a display
// can make without end.

#pragma once

#include <cstddef>
#include <cstdint>

struct wl_display;

namespace vermilion {

// The most bytes one read of a display takes: libwayland's own buffer up to 1.22, and what
// limit_wayland_reads() asks of a later one.
inline constexpr std::size_t kWaylandReadBytes = 4096;

// Holds each read of `display` to kWaylandReadBytes. From 1.22.90 on libwayland reads until the
// socket is empty, into buffers without a limit, so a display that never stops sending would keep
// the guard in one read for ever. An older libwayland has the limit built in. Call it before the
// first read.
void limit_wayland_reads(wl_display* display);

// Whether a descriptor waits in the next kWaylandReadBytes of the Wayland socket `fd`, the most
// its next read takes; seen without taking anything (recvmsg with MSG_PEEK, never waiting). One is
// enough to give a display up: none of the Wayland idle source's objects is ever sent one (the
// events of ext-idle-notify-v1, wl_seat, wl_registry, wl_callback and wl_display carry none), and
// libwayland keeps each until the display is closed, up to about a thousand of a connection. The
// copies the look makes are closed on a worker, since closing a file of a stalled FUSE mount waits.
bool wayland_descriptor_waits(int fd);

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
