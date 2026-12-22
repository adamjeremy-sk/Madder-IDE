// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The X11 helper's run: the display opened with XInput2's raw events selected, then its events
// judged and one byte a wakeup written to the guard.

#include "apps/vermilion-guard/x11_helper.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>

#include "apps/vermilion-guard/idle_x11.h"

#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
// Xlib's macro for its own int status would replace core's Status.
#undef Status

namespace vermilion {

namespace {

bool write_byte(char byte) {
    for (;;) {
        const ssize_t written = ::write(kX11HelperFd, &byte, 1);
        if (written == 1 || (written < 0 && errno == EAGAIN)) {
            return true; // a full pipe: the guard has a byte it has not read yet
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
}

// The display opened, XInput 2 checked and its four raw events selected; the first byte to write.
char open_input(Display*& display, int& xi_opcode, const std::string& name) {
    display = XOpenDisplay(name.c_str());
    if (display == nullptr) {
        return kX11HelperNoDisplay;
    }
    int event = 0;
    int error = 0;
    int major = 2;
    int minor = 2; // answered with the version both sides know
    if (!XQueryExtension(display, "XInputExtension", &xi_opcode, &event, &error) ||
        XIQueryVersion(display, &major, &minor) != Success) {
        return kX11HelperNoXInput;
    }
    unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {};
    XISetMask(bits, XI_RawKeyPress);
    XISetMask(bits, XI_RawButtonPress);
    XISetMask(bits, XI_RawMotion);
    if (major > 2 || minor >= 2) {
        XISetMask(bits, XI_RawTouchBegin);
    }
    XIEventMask mask{XIAllMasterDevices, static_cast<int>(sizeof bits), bits};
    static bool refused = false;
    refused = false;
    const auto previous = XSetErrorHandler([](Display*, XErrorEvent*) {
        refused = true;
        return 0;
    });
    XISelectEvents(display, DefaultRootWindow(display), &mask, 1);
    XSync(display, False);
    XSetErrorHandler(previous);
    return refused ? kX11HelperRefused : kX11HelperStarted;
}

} // namespace

const char* x11_helper_refusal(char first) {
    switch (first) {
    case kX11HelperStarted:
        return nullptr;
    case kX11HelperNoDisplay:
        return "Could not open the IDE's X display";
    case kX11HelperNoXInput:
        return "The X display has no XInput 2";
    case kX11HelperRefused:
        return "The X display refused to send its input events";
    default:
        return "The guard's X11 helper did not start";
    }
}

int run_x11_helper(const std::string& display) {
    struct stat pipe_status {};
    if (!is_local_x11_display(display) || ::fstat(kX11HelperFd, &pipe_status) != 0 ||
        !S_ISFIFO(pipe_status.st_mode)) {
        return 2;
    }
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    const rlimit no_core{0, 0};
    ::setrlimit(RLIMIT_CORE, &no_core);
    ::signal(SIGPIPE, SIG_IGN); // a write to a guard that has gone fails instead
    ::fcntl(kX11HelperFd, F_SETFL, ::fcntl(kX11HelperFd, F_GETFL) | O_NONBLOCK);
    Display* connection = nullptr;
    int xi_opcode = 0;
    const char first = open_input(connection, xi_opcode, display);
    if (!write_byte(first) || first != kX11HelperStarted) {
        return 1;
    }
    pollfd waits[2] = {{ConnectionNumber(connection), POLLIN, 0}, {kX11HelperFd, 0, 0}};
    for (;;) {
        waits[0].revents = 0;
        waits[1].revents = 0;
        if (XEventsQueued(connection, QueuedAlready) == 0 && ::poll(waits, 2, -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return 1;
        }
        if ((waits[1].revents & (POLLERR | POLLHUP)) != 0) {
            return 0; // the guard has gone, or stopped the source
        }
        // A closed connection is found by the read below: Xlib's handler ends the helper.
        bool input = false;
        for (int handled = 0; handled < kX11EventsPerWakeup; ++handled) {
            if (XEventsQueued(connection, QueuedAfterReading) == 0) {
                break;
            }
            XEvent event;
            XNextEvent(connection, &event);
            const XGenericEventCookie& cookie = event.xcookie;
            input = input || is_x11_raw_input(cookie.type, cookie.send_event != 0, cookie.extension,
                                              cookie.evtype, xi_opcode);
        }
        if (input && !write_byte(kX11HelperInput)) {
            return 0;
        }
    }
}

} // namespace vermilion
