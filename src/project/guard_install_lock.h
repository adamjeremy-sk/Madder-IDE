// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lock that makes the guard's install and uninstall run one at a time among the person's IDEs:
// one IDE adding a first encrypted project while another removes the last must not leave a
// running guard with no unit file, disabled, and linger turned off.

#pragma once

#include <string>

namespace vermilion {

// How long an install or uninstall waits for another IDE's to end.
inline constexpr int kGuardInstallLockMs = 60 * 1000;

// The REASON when that time ran out.
inline constexpr const char* kGuardInstallBusyReason =
    "another IDE is installing or removing the guard";

// The lock file: $XDG_RUNTIME_DIR/vermilion/guard-install.lock, or under the cache folder when
// XDG_RUNTIME_DIR is unset, empty or no absolute path, as the XDG specification has it (GLib's own
// fallback). Naming it makes nothing.
std::string guard_install_lock_path();

// flock(LOCK_EX) on the file at `path` (its missing folders made with mode 0700, the file with mode
// 0600, a link at its name not followed), tried every 50 ms for at most `wait_ms`; released when
// the lock goes (its descriptor closed, as when the IDE ends). Not copyable.
class GuardInstallLock {
public:
    GuardInstallLock(const std::string& path, int wait_ms);
    ~GuardInstallLock();
    GuardInstallLock(const GuardInstallLock&) = delete;
    GuardInstallLock& operator=(const GuardInstallLock&) = delete;

    // Whether the lock is held.
    bool held() const { return fd_ >= 0; }

private:
    int fd_ = -1;
};

} // namespace vermilion
