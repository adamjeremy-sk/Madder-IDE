// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Which idle source the guard uses for an IDE: the kinds to try for its desktop, in order, the
// first of them that starts, and the IDE's own input counted beside it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps/vermilion-guard/idle_source.h"
#include "project/guard_protocol.h"

namespace vermilion {

// The kinds of idle source to try for the IDE `ide`, in order, from what it registered with (the
// guard has no display of its own): Gnome when its desktop (XDG_CURRENT_DESKTOP) contains "GNOME",
// since Mutter offers no Wayland idle notice; Wayland when its Wayland display is a name that
// is_local_wayland_display() accepts, but on KDE's Wayland session only when the IDE was started
// with its option for KWin's notice (kde_idle_notice; Adam's decision R1d-3); X11 when its session
// type is "x11" and its display is one that is_local_x11_display() accepts. A name from the IDE
// may come from a hostile program, so any other counts as none. Pure. Empty when none fits: then
// only the IDE's own input counts.
std::vector<IdleKind> idle_kinds_to_try(const GuardIde& ide);

// Whether `ide` runs in KDE's Wayland session: its desktop contains "KDE" and it has a Wayland
// display. Pure.
bool is_kde_wayland(const GuardIde& ide);

// Where KWin's notice is used (is_kde_wayland() and kde_idle_notice), the IDE's own input counts
// for at most this long: then the project locks, whatever the notice says.
inline constexpr std::int64_t kKdeOwnInputUs = std::int64_t{60} * 60 * 1000 * 1000;

// The last input given to the schedule where KWin's notice is used: `last_input_us`, but never
// later than the IDE's own last input `ide_input_us` plus kKdeOwnInputUs less the lock time of
// `lock_minutes` (usable_lock_minutes()), so the lock comes once the IDE's own input is an hour
// old. Times in microseconds of the schedule's clock. Pure.
std::int64_t kde_notice_last_input_us(std::int64_t last_input_us, std::int64_t ide_input_us,
                                      int lock_minutes);

// The last input as the guard counts it, at `now_us`: the later of the source's, when `source` is
// not null and works, and the IDE's own (`ide_input_us`, the time of its last Activity). A source
// that has stopped or never started counts for nothing, so its loss can only bring a lock sooner.
std::int64_t combined_last_input_us(const IdleSource* source, std::int64_t ide_input_us,
                                    std::int64_t now_us);

// Makes the source of a kind for one IDE, not yet started; never null. The guard's service makes
// the real ones (X11IdleSource, GnomeIdleSource, WaylandIdleSource); tests make fakes.
using IdleSourceMaker = std::function<std::unique_ptr<IdleSource>(IdleKind kind)>;

// What the chooser tells its owner, each from the main loop, never from inside start(); any of
// them may be left empty.
struct IdleChooserEvents {
    // A kind that did not start, and why: for the guard's log.
    std::function<void(IdleKind kind, const std::string& reason)> failed;
    // Once: the source that started, or null when every kind failed.
    std::function<void(const IdleSource* source)> chosen;
    // Once at most, after a source was chosen: it stopped working, and why. Only the IDE's own
    // input counts from then on; the chooser does not try again.
    std::function<void(const std::string& reason)> stopped;
};

// Tries the kinds in their order, one at a time, and keeps the first source that starts. Used from
// one thread, as its sources are. May be destroyed inside any of its callbacks.
class IdleChooser {
public:
    IdleChooser(std::vector<IdleKind> kinds, IdleSourceMaker make, IdleChooserEvents events);
    ~IdleChooser();
    IdleChooser(const IdleChooser&) = delete;
    IdleChooser& operator=(const IdleChooser&) = delete;

    // Starts the first kind. With no kinds nothing is tried and no event comes.
    void start();

    // The chosen source while it works, else null.
    const IdleSource* source() const;

    // combined_last_input_us() with the chosen source.
    std::int64_t last_input_us(std::int64_t ide_input_us, std::int64_t now_us) const;

private:
    void try_next();
    void on_started(const Status& status);
    void on_stopped(const std::string& reason);

    std::vector<IdleKind> kinds_;
    std::size_t next_ = 0;
    IdleSourceMaker make_;
    IdleChooserEvents events_;
    std::unique_ptr<IdleSource> trying_; // the source being started
    std::unique_ptr<IdleSource> chosen_; // the source that started
    // False once the chooser is gone: a callback that destroyed it is not followed by more work.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace vermilion
