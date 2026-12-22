// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A D-Bus daemon of a test's own for its fakes, started without touching the process's
// environment: GTestDBus sets DBUS_SESSION_BUS_ADDRESS and unsets DISPLAY, which is unsafe once
// GLib's worker threads run (R1c-11, R1d-12).

#pragma once

namespace test_bus {

struct PrivateBus;

// Starts a dbus-daemon (a child of this process, ended with it: PR_SET_PDEATHSIG) on a socket in a
// folder of its own, with a policy that lets every connection own any name and call anything, and
// no service folders (nothing is started on demand). Never null: when it could not start, a test
// failure is added and its address is empty.
PrivateBus* private_bus_up();

// The bus's address ("unix:path=...,guid=..."), or "" when it did not start.
const char* private_bus_address(const PrivateBus* bus);

// Ends the daemon (SIGTERM to its own child, then waits), removes its folder and frees `bus`.
void private_bus_down(PrivateBus* bus);

} // namespace test_bus
