// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The idle source of Wayland desktops other than GNOME: the input-only idle notice of
// ext-idle-notify-v1 version 2, which idle inhibitors do not hold back, and the idle state that
// its two notices give.

#pragma once

#include <cstdint>
#include <string>

#include "apps/vermilion-guard/idle_source.h"
#include "apps/vermilion-guard/off_loop_open.h"

struct ext_idle_notification_v1;
struct ext_idle_notifier_v1;
struct wl_callback;
struct wl_display;
typedef struct _GSource GSource;

namespace vermilion {

// The notice's time without input: `idled` comes a second after the last input.
inline constexpr std::int64_t kWaylandIdleUs = 1000 * 1000;
// The compositor is asked to answer (wl_display_sync) every kWaylandSyncMs, and must answer within
// kWaylandAnswerMs: one that stopped (hung, or stopped by a signal) would say "not idle" for ever.
inline constexpr int kWaylandSyncMs = 10 * 1000;
inline constexpr int kWaylandAnswerMs = 5 * 1000;

// What the compositor tells: the two notices of an idle notification, and its answer to a sync.
enum class WaylandNotice {
    Idled,    // no input for kWaylandIdleUs
    Resumed,  // input came after Idled
    Answered, // a sync came back: the compositor was there
};

// What the compositor has said so far.
struct WaylandIdleState {
    bool idle = false;              // Idled came, and no Resumed since
    std::int64_t last_input_us = 0; // the last input the notices show for sure (monotonic clock)
    std::int64_t answered_us = 0;   // when it last showed it was there: an answer or a notice
};

// The state of a notification asked for at `asked_us`, just after the compositor answered: not
// idle until Idled comes, with no input known before the asking.
WaylandIdleState wayland_start_state(std::int64_t asked_us);

// The state after `notice`, read at `at_us`. Idled: idle, the last input kWaylandIdleUs before it.
// Resumed: not idle, the last input at it. Answered: only the time of the answer. Every notice is
// an answer too. The last input never goes back. Pure.
WaylandIdleState next_wayland_state(const WaylandIdleState& state, WaylandNotice notice,
                                    std::int64_t at_us);

// The last input at `now_us`: while idle, the state's; while not idle, input came within the
// notice's second before the compositor's last answer, so the earlier of `now_us` and that answer
// less kWaylandIdleUs, never earlier than the state's. A compositor that stops answering therefore
// never moves it. Either way it is never later than the input was, and never goes back while the
// notices are read in time. Pure.
std::int64_t wayland_last_input_us(const WaylandIdleState& state, std::int64_t now_us);

// Whether `display` is a WAYLAND_DISPLAY the source connects to: a plain socket name without a
// slash, found in the runtime folder, or an absolute path. Pure.
bool is_local_wayland_display(const std::string& display);

// The idle source of a Wayland session whose compositor offers ext_idle_notifier_v1 at version 2
// or later (KWin 6.4, wlroots 0.19 and so sway 1.11 and labwc 0.9, Hyprland 0.48, COSMIC, niri
// 25.02: FACTS Q2). start() refuses a name that is_local_wayland_display() does not accept, and on
// a worker thread (OffLoopOpen) connects to the IDE's display (a socket of its own handed to
// wl_display_connect_to_fd(), so neither WAYLAND_SOCKET nor the guard's own environment counts),
// learns the globals with one round trip, and binds the notifier at version 2 and the first
// wl_seat; a display that has not answered within `limit_ms` is given up. Back on the main loop it
// asks get_input_idle_notification with a timeout of kWaylandIdleUs. A compositor that offers only
// version 1 (Kubuntu 24.04's KWin 5.27, sway 1.9) is refused: version 1's notice obeys idle
// inhibitors, so a video player would hold a lock back. The connection is read in the main loop,
// where reading never waits (wl_display_prepare_read, read_events, dispatch_pending, flush); a
// connection lost, a protocol error, a sync not answered within `answer_ms` (one is sent every
// `sync_ms`), the bound seat or notifier removed (global_remove), or more than
// kWaylandMostDescriptors descriptors sent (peek_wayland_descriptors() before each read) stops the
// source. libwayland's log is kept quiet (quiet_wayland_log()).
class WaylandIdleSource final : public IdleSource {
public:
    // `display` is the IDE's WAYLAND_DISPLAY: an absolute path, or the name of a socket in
    // `runtime_dir` (the guard's XDG_RUNTIME_DIR, which is the person's as the IDE's is).
    // The tests shorten `limit_ms`, `sync_ms` and `answer_ms`.
    WaylandIdleSource(std::string display, std::string runtime_dir, int limit_ms = kDisplayOpenMs,
                      int sync_ms = kWaylandSyncMs, int answer_ms = kWaylandAnswerMs);
    ~WaylandIdleSource() override;
    WaylandIdleSource(const WaylandIdleSource&) = delete;
    WaylandIdleSource& operator=(const WaylandIdleSource&) = delete;

    IdleKind kind() const override { return IdleKind::Wayland; }
    // A refusal says why: an unusable name, no connection or no answer in time, no notifier, only
    // version 1 of it, or no seat.
    void start(IdleSourceEvents events) override;
    bool working() const override { return working_; }
    std::int64_t last_input_us(std::int64_t now_us) const override;

private:
    struct Callbacks;
    friend struct Callbacks;

    void opened(const OpenedHandle& opened);
    void read_connection(bool failed);
    void ask_answer();
    void stop(const char* reason);

    std::string display_name_;
    std::string runtime_dir_;
    int limit_ms_ = kDisplayOpenMs;
    int sync_ms_ = kWaylandSyncMs;
    int answer_ms_ = kWaylandAnswerMs;
    void* bound_ = nullptr; // what the worker made (the display, the registry, the bound objects)
    wl_display* display_ = nullptr; // once opened
    ext_idle_notification_v1* notification_ = nullptr;
    GSource* watch_ = nullptr;    // the connection's descriptor in the main loop
    GSource* syncing_ = nullptr;  // the next sync
    GSource* late_ = nullptr;     // the end of the time for the sync's answer
    wl_callback* sync_ = nullptr; // the sync not yet answered
    IdleSourceEvents events_;
    bool working_ = false;
    int received_ = 0; // descriptors the display has sent
    WaylandIdleState state_;
    OffLoopOpen opening_; // last: given up first when the source goes
};

} // namespace vermilion
