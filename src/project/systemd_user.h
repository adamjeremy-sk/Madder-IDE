// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The person's own systemd user manager on the user bus: its unit files enabled and disabled, its
// units started, stopped and asked for their state, and its configuration reloaded.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/result.h"

typedef struct _GDBusConnection GDBusConnection;
typedef struct _GError GError;

namespace vermilion {

// The user manager's names on the user bus (the person's session bus).
inline constexpr const char* kSystemdBusName = "org.freedesktop.systemd1";
inline constexpr const char* kSystemdPath = "/org/freedesktop/systemd1";
inline constexpr const char* kSystemdManager = "org.freedesktop.systemd1.Manager";
inline constexpr const char* kSystemdUnit = "org.freedesktop.systemd1.Unit";
// The error the user manager gives for a unit it has not loaded or a unit file it cannot find.
inline constexpr const char* kSystemdNoSuchUnit = "org.freedesktop.systemd1.NoSuchUnit";

// How long a call to the user manager may take before Vermilion stops waiting.
inline constexpr int kSystemdTimeoutMs = 10 * 1000;

// The REASON of a call that found no user manager on the bus, and of one it did not answer.
inline constexpr const char* kNoSystemdReason = "the systemd user manager is not running";
inline constexpr const char* kSystemdTimedOutReason =
    "the systemd user manager did not answer in time";

// Why a call to a service on a bus failed, for a message: `absent` when nothing on the bus has the
// service's name, `late` when it did not answer in the call's time, else "WHO's METHOD failed: "
// and the service's own words without GDBus's prefix, cut to 200 printable ASCII characters
// ("WHO's METHOD failed" alone when `error` is null, as GDBus leaves it for a closed connection).
std::string bus_failure_reason(GError* error, const char* who, const char* method,
                               const char* absent, const char* late);

// The person's own systemd user manager on a connection to the user bus that it keeps a reference
// to. No polkit is involved: the manager trusts its own user. Every call waits for its answer, at
// most the client's time, so the IDE makes them from a worker thread; GDBus connections may be
// used from any thread. A failed call's error is its REASON (bus_failure_reason(), "systemd" as
// WHO). Unit names go as they are given. Not copyable.
class SystemdUser {
public:
    // A client on `user_bus` whose calls wait at most `timeout_ms` (the tests give a shorter time).
    // With a null `user_bus` (no user bus) every call fails with kNoSystemdReason.
    explicit SystemdUser(GDBusConnection* user_bus, int timeout_ms = kSystemdTimeoutMs);

    // Reload: the manager reads its unit files again, which it does not do by itself after a unit
    // file is written or enabled.
    Status reload() const;
    // EnableUnitFiles of `names`, persistent (not runtime) and not forced: the links their
    // [Install] sections ask for are made in ~/.config/systemd/user/. A unit file the manager
    // cannot find fails.
    Status enable_unit_files(const std::vector<std::string>& names) const;
    // DisableUnitFiles of `names`, persistent: their links are removed. A unit file the manager
    // cannot find counts as disabled.
    Status disable_unit_files(const std::vector<std::string>& names) const;
    // StartUnit of `name` in the mode "replace". It answers once the start is queued: whether the
    // unit then runs is its ActiveState.
    Status start_unit(const std::string& name) const;
    // RestartUnit of `name` in the mode "replace": a running unit is stopped and started again
    // (its program as it is on disk now), a stopped one started. It answers once queued.
    Status restart_unit(const std::string& name) const;
    // StopUnit of `name` in the mode "replace". It answers once the stop is queued: a caller that
    // must know the unit has stopped asks active_state() until it is neither "active" nor
    // "deactivating". A unit the manager has not loaded counts as stopped.
    Status stop_unit(const std::string& name) const;
    // The ActiveState of the unit `name` ("active", "inactive", "activating", "deactivating",
    // "failed", ...); "inactive" when the manager has not loaded it. Never loads it.
    Result<std::string> active_state(const std::string& name) const;

private:
    struct Unref {
        void operator()(GDBusConnection* connection) const;
    };

    std::unique_ptr<GDBusConnection, Unref> connection_;
    int timeout_ms_ = kSystemdTimeoutMs;
};

} // namespace vermilion
