// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The session's core: the programs the guard never ends, even when they hold the drive (the
// display server, the session manager, the window manager, the panel, the screen locker and the
// idle daemon that starts it, systemd and the bus), since ending one would end or break the
// person's session, or unlock its screen.

#pragma once

#include <sys/types.h>

#include <array>
#include <string_view>
#include <vector>

#include "apps/vermilion-guard/drive_users.h"

namespace vermilion {

// The core's processes the guard knows by their pid.
struct SessionCore {
    std::vector<pid_t> leaders; // the leaders of the person's logind sessions
    pid_t user_manager = 0;     // the person's systemd user manager; 0 when not known
};

// The core's programs by their comm, as the kernel truncates it to 15 bytes ("gnome-session-b" is
// gnome-session-binary). File managers and their helpers (nautilus, Thunar, gvfsd-*, tumblerd,
// tracker-*) are not among them: they are ended like any program.
inline constexpr std::array<std::string_view, 66> kSessionCoreNames = {
    // The display servers, compositors and window managers.
    "Xorg", "Xwayland", "gnome-shell", "kwin_wayland", "kwin_x11", "sway", "Hyprland",
    "cosmic-comp", "labwc", "niri", "mutter", "marco", "xfwm4", "openbox", "cinnamon", "budgie-wm",
    "i3",
    // The session managers, the programs that start a session, panels and desktops.
    "gnome-session-b", "gnome-session-c", "gdm-wayland-ses", "gdm-x-session", "plasmashell",
    "ksmserver", "kwin_wayland_wr", "startplasma-way", "startplasma-x11", "plasma_session",
    "xfce4-session", "xfce4-panel", "xfdesktop", "xfsettingsd", "cosmic-session", "cosmic-panel",
    "mate-session", "mate-panel", "cinnamon-sessio", "lxqt-session", "lxqt-panel", "budgie-panel",
    "waybar",
    // The screen lockers (ending one would unlock the screen, or show what it covers) and the
    // idle daemons that start them (ending one would turn the automatic lock off).
    "gnome-screensav", "xfce4-screensav", "mate-screensave", "cinnamon-screen", "light-locker",
    "xscreensaver", "xscreensaver-gf", "kscreenlocker_g", "i3lock", "swaylock", "hyprlock",
    "gtklock", "waylock", "xsecurelock", "slock", "xss-lock", "xautolock", "swayidle", "hypridle",
    // systemd, the session's bus and the accessibility bus.
    "systemd", "dbus-daemon", "dbus-broker", "dbus-broker-lau", "dbus-run-sessio",
    "at-spi-bus-laun", "at-spi2-registr"};

// Whether `user` is of the session's core: one of `core`'s pids, or a comm of kSessionCoreNames
// exactly. A program of the person may take such a comm to stay running; the guard then unmounts
// the drive by force instead, so nothing new can reach it.
bool is_session_core(const DriveUser& user, const SessionCore& core);

} // namespace vermilion
