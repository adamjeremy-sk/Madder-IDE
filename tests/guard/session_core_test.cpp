// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the session's core: its programs by their comm, its leaders and user manager by pid.

#include "apps/vermilion-guard/session_core.h"

#include <gtest/gtest.h>

#include <string>

namespace {

using vermilion::DriveUser;
using vermilion::is_session_core;
using vermilion::SessionCore;

TEST(SessionCore, NamesFitTheKernelsComm) {
    for (const std::string_view name : vermilion::kSessionCoreNames) {
        SCOPED_TRACE(std::string(name));
        EXPECT_FALSE(name.empty());
        EXPECT_LE(name.size(), 15u);
    }
}

TEST(SessionCore, KnowsItsProgramsByTheirExactComm) {
    for (const std::string_view name : vermilion::kSessionCoreNames) {
        EXPECT_TRUE(is_session_core({1000, std::string(name), 1, vermilion::kHoldFile}, {}))
            << name;
    }
    // File managers, their helpers and other programs are ended like any program.
    const char* others[] = {
        "nautilus",        "Thunar", "thunar", "gvfsd-fuse", "gvfsd-metadata",       "tumblerd",
        "tracker-miner-f", "bash",   "xorg",   "Xorg ",      "gnome-session-binary", ""};
    for (const char* name : others) {
        EXPECT_FALSE(is_session_core({1000, name, 1, vermilion::kHoldFile}, {})) << name;
    }
}

TEST(SessionCore, NeverEndsTheScreenLockersIdleDaemonsAndSessionStarters) {
    // A locker started from a terminal in the project holds the drive by its working folder:
    // ending it would unlock the screen while the person is away. The idle daemons that start
    // the lockers, and the session's own programs, are kept for the same reason.
    const char* kept[] = {
        "gnome-screensav", "xfce4-screensav", "mate-screensave", "cinnamon-screen",
        "light-locker",    "xscreensaver",    "xscreensaver-gf", "kscreenlocker_g",
        "i3lock",          "swaylock",        "hyprlock",        "gtklock",
        "waylock",         "xsecurelock",     "slock",           "xss-lock",
        "xautolock",       "swayidle",        "hypridle",        "gdm-wayland-ses",
        "gdm-x-session",   "gnome-session-c", "kwin_wayland_wr", "startplasma-way",
        "startplasma-x11", "plasma_session",  "dbus-run-sessio", "budgie-wm",
        "budgie-panel",    "lxqt-panel",      "cosmic-panel",    "i3",
        "waybar",          "at-spi2-registr"};
    for (const char* name : kept) {
        EXPECT_TRUE(is_session_core({1000, name, 1, vermilion::kHoldFolder}, {})) << name;
    }
}

TEST(SessionCore, KnowsItsLeadersAndUserManagerByPid) {
    SessionCore core;
    core.leaders = {4242, 5151};
    core.user_manager = 77;
    struct Case {
        pid_t pid;
        bool core;
    };
    const Case cases[] = {{4242, true}, {5151, true}, {77, true}, {78, false}, {1, false}};
    for (const Case& one : cases) {
        EXPECT_EQ(is_session_core({one.pid, "bash", 1, vermilion::kHoldFolder}, core), one.core)
            << one.pid;
    }
    // A user manager not known (0) is no pid's.
    EXPECT_FALSE(is_session_core({0, "bash", 1, vermilion::kHoldFolder}, SessionCore{}));
}

} // namespace
