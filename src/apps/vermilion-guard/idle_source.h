// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the guard asks of a source of idle time: when the person last gave input anywhere on the
// computer, as the IDE's desktop tells it, and whether the source still works.

#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "core/result.h"

namespace vermilion {

// The kinds of idle source, in the order the guard tries them (idle_kinds_to_try()).
enum class IdleKind {
    Gnome,   // Mutter's idle monitor over D-Bus (idle_gnome.h)
    Wayland, // the input-only idle notice of ext-idle-notify-v1, version 2 (idle_wayland.h)
    X11,     // XInput2's raw input events (idle_x11.h)
};

// What a source tells its owner, each from the main loop it was started on, never from inside
// start(). Either may be left empty.
struct IdleSourceEvents {
    // Once: ok when the source works, else why it cannot, in a plain sentence.
    std::function<void(const Status& status)> started;
    // Once at most, after `started` gave ok: the source has stopped working (its display or its
    // desktop's service is gone), and says why. It does not start again.
    std::function<void(const std::string& reason)> stopped;
};

// A source of the time of the person's last input anywhere on the computer: a key, a button, a
// pointer's move or a touch, as the desktop of one IDE tells it. It keeps the time only, never
// what the input was. Used from one thread: its callbacks come from the main context that was the
// thread's default when start() was called. A source may be destroyed inside any of its own
// callbacks; destroying it stops it, and no callback comes after that.
class IdleSource {
public:
    virtual ~IdleSource() = default;

    virtual IdleKind kind() const = 0;

    // Starts watching, once; the answer comes through `events.started`.
    virtual void start(IdleSourceEvents events) = 0;

    // Whether the source works: `started` gave ok and `stopped` has not come.
    virtual bool working() const = 0;

    // The time of the last input the source has seen, in microseconds of the monotonic clock
    // (g_get_monotonic_time()), asked at `now_us` of that clock. Before any input it is about the
    // time the source started, or what the desktop said of the time before. It never goes back,
    // and it moves only when there was input (Wayland's: also during its notice's first second),
    // so that a person away from the computer gives the same time at every call, and a countdown
    // is not cancelled by the jitter of a reading. Meaningful while working(); after a stop it
    // stays at its last value.
    virtual std::int64_t last_input_us(std::int64_t now_us) const = 0;
};

} // namespace vermilion
