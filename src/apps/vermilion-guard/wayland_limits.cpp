// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The descriptors a Wayland display sends, counted by a look at its socket, and libwayland's log
// kept to a few lines a minute.

#include "apps/vermilion-guard/wayland_limits.h"

#include <glib.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include <wayland-client.h>

#include "apps/vermilion-guard/worker_task.h"

namespace vermilion {

namespace {

constexpr int kMostInOneMessage = 253; // the kernel's SCM_MAX_FD
constexpr std::int64_t kMinuteUs = 60 * 1000 * 1000;

std::mutex g_log_mutex;
WaylandLogWindow g_log_window; // under g_log_mutex

void write_log(const char* format, va_list arguments) {
    char line[256];
    std::vsnprintf(line, sizeof line, format, arguments);
    line[std::strcspn(line, "\n")] = '\0';
    const std::lock_guard<std::mutex> held(g_log_mutex);
    if (wayland_log_allowed(g_log_window, g_get_monotonic_time())) {
        g_message("libwayland: %s", line);
    }
}

} // namespace

int peek_wayland_descriptors(int fd) {
    char data[4096];
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int) * kMostInOneMessage)];
    iovec into{data, sizeof data};
    msghdr message{};
    message.msg_iov = &into;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof control;
    if (::recvmsg(fd, &message, MSG_PEEK | MSG_DONTWAIT | MSG_CMSG_CLOEXEC) <= 0) {
        return 0;
    }
    std::vector<int> copies;
    for (cmsghdr* header = CMSG_FIRSTHDR(&message); header != nullptr;
         header = CMSG_NXTHDR(&message, header)) {
        if (header->cmsg_level == SOL_SOCKET && header->cmsg_type == SCM_RIGHTS) {
            const std::size_t count = (header->cmsg_len - CMSG_LEN(0)) / sizeof(int);
            const std::size_t first = copies.size();
            copies.resize(first + count);
            std::memcpy(copies.data() + first, CMSG_DATA(header), count * sizeof(int));
        }
    }
    const int seen = static_cast<int>(copies.size());
    if (!copies.empty()) {
        run_on_worker(
            [copies] {
                for (const int copy : copies) {
                    ::close(copy);
                }
            },
            [] {});
    }
    return (message.msg_flags & MSG_CTRUNC) != 0 ? seen + kWaylandMostDescriptors + 1 : seen;
}

bool wayland_log_allowed(WaylandLogWindow& window, std::int64_t now_us) {
    if (!window.begun || now_us - window.start_us >= kMinuteUs || now_us < window.start_us) {
        window = WaylandLogWindow{true, now_us, 0};
    }
    if (window.lines >= kWaylandLogLines) {
        return false;
    }
    ++window.lines;
    return true;
}

void quiet_wayland_log() {
    static std::once_flag once;
    std::call_once(once, [] { wl_log_set_handler_client(write_log); });
}

} // namespace vermilion
