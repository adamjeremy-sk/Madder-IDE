// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A connection of Vermilion's own to the system bus, reached at its fixed socket and never where
// the environment says, and the words for logind, which both the IDE and the guard call on it.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "project/udisks_client.h"

typedef struct _GDBusConnection GDBusConnection;

namespace vermilion {

// The REASON of a call that found no logind on the system bus, and of one it did not answer.
inline constexpr const char* kNoLogindReason = "logind is not running";
inline constexpr const char* kLogindTimedOutReason = "logind did not answer in time";

// How long connect_system_bus() waits for the bus.
inline constexpr int kSystemBusConnectMs = 5 * 1000;

struct SystemBusUnref {
    void operator()(GDBusConnection* connection) const;
};
using SystemBus = std::unique_ptr<GDBusConnection, SystemBusUnref>;

// A new connection to the system bus at the first of `sockets` that exists
// (kSystemBusSockets: /run/dbus/system_bus_socket, then /var/run/...), never where
// DBUS_SYSTEM_BUS_ADDRESS says, so a program of the same person cannot point Vermilion at a fake
// logind (as UdisksClient::system() does for udisks). No other code holds it, so none can close
// it. Null when no socket exists, or the bus has not finished its handshake and Hello within
// `timeout_ms` (a bus daemon stopped or wedged). It waits for the bus: call it from a worker.
// A connection that closes (the bus restarted, an I/O error) stays closed: its owner watches its
// "closed" signal (the guard's service tells main, which ends the guard).
SystemBus connect_system_bus(const std::vector<std::string>& sockets = kSystemBusSockets,
                             int timeout_ms = kSystemBusConnectMs);

} // namespace vermilion
