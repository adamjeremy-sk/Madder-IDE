// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A stand-in compositor for the guard's tests, a program of its own: a Wayland display that offers
// one seat and version 2 of the idle notice, so the tests reach the source's version-2 path on any
// computer, and can stop the display, give it input, take its seat away or push descriptors.

#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <wayland-server.h>

#include "ext-idle-notify-v1-server-protocol.h"

namespace {

// The one input-only notification a client asked for, and its timer.
struct Notice {
    wl_resource* resource = nullptr;
    wl_event_source* timer = nullptr;
    std::uint32_t timeout_ms = 0;
    bool idle = false;
};

Notice g_notice;
wl_global* g_seat = nullptr;
wl_client* g_client = nullptr; // the one that bound the notifier

int timed_out(void*) {
    if (g_notice.resource != nullptr && !g_notice.idle) {
        g_notice.idle = true;
        ext_idle_notification_v1_send_idled(g_notice.resource);
    }
    return 0;
}

// SIGUSR1: input. Resumed when idle; the timeout starts again.
int input(int, void*) {
    if (g_notice.resource != nullptr) {
        if (g_notice.idle) {
            g_notice.idle = false;
            ext_idle_notification_v1_send_resumed(g_notice.resource);
        }
        wl_event_source_timer_update(g_notice.timer, static_cast<int>(g_notice.timeout_ms));
    }
    return 0;
}

// SIGUSR2: the seat goes, as when a compositor removes its seat.
int seat_gone(int, void*) {
    if (g_seat != nullptr) {
        wl_global_destroy(g_seat);
        g_seat = nullptr;
    }
    return 0;
}

// SIGHUP: 900 descriptors of /dev/null pushed to the client, ten at a time, each batch carried by
// a wl_display.delete_id event of an id it never had (a stream socket does not deliver
// descriptors without data); libwayland-client keeps them all, as review 1d's probe showed.
int push_descriptors(int, void*) {
    if (g_client == nullptr) {
        return 0;
    }
    wl_client_flush(g_client);
    const int fd = wl_client_get_fd(g_client);
    const int junk = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    for (std::uint32_t round = 0; round < 90 && junk >= 0; ++round) {
        int fds[10];
        for (int& each : fds) {
            each = junk;
        }
        std::uint32_t event[3] = {1, (12u << 16) | 1u, 0xff000000u + round};
        iovec data{event, sizeof event};
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof fds)];
        msghdr message{};
        message.msg_iov = &data;
        message.msg_iovlen = 1;
        message.msg_control = control;
        message.msg_controllen = sizeof control;
        cmsghdr* header = CMSG_FIRSTHDR(&message);
        header->cmsg_level = SOL_SOCKET;
        header->cmsg_type = SCM_RIGHTS;
        header->cmsg_len = CMSG_LEN(sizeof fds);
        std::memcpy(CMSG_DATA(header), fds, sizeof fds);
        if (::sendmsg(fd, &message, MSG_DONTWAIT | MSG_NOSIGNAL) < 0) {
            break;
        }
    }
    if (junk >= 0) {
        ::close(junk);
    }
    return 0;
}

void destroyed(wl_client*, wl_resource* resource) {
    wl_resource_destroy(resource);
}

void notice_gone(wl_resource*) {
    g_notice.resource = nullptr;
}

const struct ext_idle_notification_v1_interface kNoticeRequests = {destroyed};

void notice_for(wl_client* client, wl_resource* notifier, std::uint32_t id, std::uint32_t timeout,
                wl_resource*) {
    g_notice.resource = wl_resource_create(client, &ext_idle_notification_v1_interface,
                                           wl_resource_get_version(notifier), id);
    wl_resource_set_implementation(g_notice.resource, &kNoticeRequests, nullptr, notice_gone);
    g_notice.timeout_ms = timeout;
    g_notice.idle = false;
    wl_event_source_timer_update(g_notice.timer, static_cast<int>(timeout));
}

const struct ext_idle_notifier_v1_interface kNotifierRequests = {destroyed, notice_for, notice_for};

void bind_notifier(wl_client* client, void*, std::uint32_t version, std::uint32_t id) {
    wl_resource* resource =
        wl_resource_create(client, &ext_idle_notifier_v1_interface, static_cast<int>(version), id);
    wl_resource_set_implementation(resource, &kNotifierRequests, nullptr, nullptr);
    g_client = client;
}

void bind_seat(wl_client* client, void*, std::uint32_t version, std::uint32_t id) {
    wl_resource_create(client, &wl_seat_interface, static_cast<int>(version), id);
}

// A socket listening at `path`, or -1. It is made under another name and renamed into place
// once it listens, so a client that finds it can connect at once.
int listening(const std::string& path) {
    const std::string made = path + ".new";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (made.size() >= sizeof address.sun_path) {
        return -1;
    }
    std::memcpy(address.sun_path, made.c_str(), made.size() + 1);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || ::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 ||
        ::listen(fd, 8) != 0 || std::rename(made.c_str(), path.c_str()) != 0) {
        return -1;
    }
    return fd;
}

} // namespace

// Usage: vermilion_guard_test_compositor SOCKET. Serves until the test that started it ends.
int main(int argc, char** argv) {
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    sigset_t handled;
    sigemptyset(&handled);
    sigaddset(&handled, SIGUSR1);
    sigaddset(&handled, SIGUSR2);
    sigaddset(&handled, SIGHUP);
    ::sigprocmask(SIG_BLOCK, &handled, nullptr); // read through the event loop's signalfd
    wl_display* display = wl_display_create();
    const int socket = argc == 2 ? listening(argv[1]) : -1;
    if (display == nullptr || socket < 0 || wl_display_add_socket_fd(display, socket) != 0) {
        return 1;
    }
    wl_event_loop* loop = wl_display_get_event_loop(display);
    g_notice.timer = wl_event_loop_add_timer(loop, timed_out, nullptr);
    wl_event_loop_add_signal(loop, SIGUSR1, input, nullptr);
    wl_event_loop_add_signal(loop, SIGUSR2, seat_gone, nullptr);
    wl_event_loop_add_signal(loop, SIGHUP, push_descriptors, nullptr);
    g_seat = wl_global_create(display, &wl_seat_interface, 1, nullptr, bind_seat);
    wl_global_create(display, &ext_idle_notifier_v1_interface, 2, nullptr, bind_notifier);
    wl_display_run(display);
    return 0;
}
