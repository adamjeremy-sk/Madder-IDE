// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The XFCE screensaver's state on the session bus: the guard's second sign that the screen locked,
// since xfce4-screensaver locks at logind's Lock but never sets the session's LockedHint.

#pragma once

#include <functional>
#include <memory>

typedef struct _GCancellable GCancellable;
typedef struct _GDBusConnection GDBusConnection;

namespace vermilion {

// xfce4-screensaver's names on the session bus.
inline constexpr const char* kXfceScreenSaverName = "org.xfce.ScreenSaver";
inline constexpr const char* kXfceScreenSaverPath = "/org/xfce/ScreenSaver";
inline constexpr const char* kXfceScreenSaverInterface = "org.xfce.ScreenSaver";

// xfconfd, which keeps XFCE's settings, and xfce4-screensaver's setting of its locking.
inline constexpr const char* kXfconfName = "org.xfce.Xfconf";
inline constexpr const char* kXfconfPath = "/org/xfce/Xfconf";
inline constexpr const char* kXfconfInterface = "org.xfce.Xfconf";
inline constexpr const char* kXfceScreenSaverChannel = "xfce4-screensaver";
inline constexpr const char* kXfceLockEnabled = "/lock/enabled";
// xfconfd's error for a property never set: xfce4-screensaver then uses its default (locking on).
inline constexpr const char* kXfconfUnset = "org.xfce.Xfconf.Error.PropertyNotFound";

// How long GetActive may take.
inline constexpr int kXfceScreenSaverCallMs = 5 * 1000;

// The watch, on a connection to the session bus (the user bus the guard shares with the desktop)
// that it keeps a reference to, used from the main thread only; nothing in it waits. start()
// watches the screensaver's name: each time it appears, GetActive is asked (never starting the
// screensaver); its ActiveChanged signal is followed; when the name leaves the bus (the
// screensaver ended), it is not active. Active means the screensaver shows, which locks the screen
// only when its locking is on (with it off, it also shows from idle with no locker): so each time
// it becomes active, xfconfd's GetProperty("xfce4-screensaver", "/lock/enabled") is asked; a
// property never set is the default (on), and no answer, an error or another type counts as off.
// Locked means both. `changed` is told each change of locked() on the main loop and may destroy
// the watch. Not copyable.
class XfceScreenSaverWatch {
public:
    XfceScreenSaverWatch(GDBusConnection* session_bus, std::function<void(bool active)> changed,
                         int call_ms = kXfceScreenSaverCallMs);
    ~XfceScreenSaverWatch();
    XfceScreenSaverWatch(const XfceScreenSaverWatch&) = delete;
    XfceScreenSaverWatch& operator=(const XfceScreenSaverWatch&) = delete;

    // Watches the screensaver's name and follows its signal.
    void start();
    // Whether the screensaver says it is active; false while it is not on the bus.
    bool active() const { return active_; }
    // Whether it is active and its locking is on (as xfconfd said since it became active).
    bool locked() const { return active_ && lock_on_; }

private:
    struct Link;
    struct Callbacks;
    friend struct Callbacks;

    void set(bool active);
    void lock_known(unsigned asked, bool on); // xfconfd's answer to the asking `asked`
    void tell();                              // `changed` when locked() changed

    GDBusConnection* bus_ = nullptr;
    std::function<void(bool)> changed_;
    int call_ms_ = kXfceScreenSaverCallMs;
    GCancellable* cancellable_ = nullptr;
    std::shared_ptr<Link> link_; // the callbacks reach the watch through it; cut when it goes
    unsigned watch_ = 0;
    unsigned subscription_ = 0;
    bool active_ = false;
    bool lock_on_ = false; // xfconfd's answer since the screensaver became active
    unsigned asked_ = 0;   // the askings of the setting, so that a late answer is passed over
    bool told_ = false;    // locked() as last told
};

} // namespace vermilion
