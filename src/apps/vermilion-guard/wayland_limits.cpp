// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What one read of a Wayland display may take, the descriptors in it, seen by a look at its socket
// beforehand, and libwayland's log kept to a few lines a minute.

#include "apps/vermilion-guard/wayland_limits.h"

#include <dlfcn.h>
#include <glib.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdarg>
#include <cstddef>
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

void limit_wayland_reads(wl_display* display) {
    using SetMost = void (*)(wl_display*, std::size_t);
    // Looked up as the guard runs: libwayland has it since 1.22.90, Ubuntu 24.04's has not.
    const auto set_most =
        reinterpret_cast<SetMost>(::dlsym(RTLD_DEFAULT, "wl_display_set_max_buffer_size"));
    if (set_most != nullptr) {
        set_most(display, kWaylandReadBytes);
    }
}

bool wayland_descriptor_waits(int fd) {
    char data[kWaylandReadBytes];
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int) * kMostInOneMessage)];
    iovec into{data, sizeof data};
    msghdr message{};
    message.msg_iov = &into;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof control;
    // The kernel joins the messages that wait until one with descriptors, and ends the look there.
    if (::recvmsg(fd, &message, MSG_PEEK | MSG_DONTWAIT | MSG_CMSG_CLOEXEC) <= 0) {
        return false;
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
    if (copies.empty()) {
        return (message.msg_flags & MSG_CTRUNC) != 0; // the guard has no room for a copy
    }
    run_on_worker(
        [copies] {
            for (const int copy : copies) {
                ::close(copy);
            }
        },
        [] {});
    return true;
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
