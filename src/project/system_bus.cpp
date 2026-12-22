// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The system bus reached at its first fixed socket that exists.

#include "project/system_bus.h"

#include <gio/gio.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace vermilion {

void SystemBusUnref::operator()(GDBusConnection* connection) const {
    g_object_unref(connection);
}

SystemBus connect_system_bus(const std::vector<std::string>& sockets, int timeout_ms) {
    const auto found = std::find_if(sockets.begin(), sockets.end(), [](const std::string& socket) {
        return g_file_test(socket.c_str(), G_FILE_TEST_EXISTS);
    });
    if (found == sockets.end()) {
        return nullptr;
    }
    g_autofree char* escaped = g_dbus_address_escape_value(found->c_str());
    const std::string address = std::string("unix:path=") + escaped;
    // The handshake and Hello wait on the socket: a timer thread cancels them at the time.
    g_autoptr(GCancellable) cancellable = g_cancellable_new();
    std::mutex mutex;
    std::condition_variable woken;
    bool connected = false;
    std::thread timer([&] {
        std::unique_lock<std::mutex> held(mutex);
        if (!woken.wait_for(held, std::chrono::milliseconds(timeout_ms),
                            [&connected] { return connected; })) {
            g_cancellable_cancel(cancellable);
        }
    });
    GDBusConnection* connection = g_dbus_connection_new_for_address_sync(
        address.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, cancellable, nullptr);
    {
        const std::lock_guard<std::mutex> held(mutex);
        connected = true;
    }
    woken.notify_one();
    timer.join();
    return SystemBus(connection);
}

} // namespace vermilion
