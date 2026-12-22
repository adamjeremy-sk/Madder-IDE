// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE's side of the guard's install: its systemd unit, enabled and started in the person's own
// user manager, and logind's linger, so the guard starts at boot and outlives a logout; and all of
// it undone when no encrypted project is left.

#pragma once

#include <sys/types.h>

#include <string>

#include "core/result.h"
#include "project/guard_install_lock.h"
#include "project/system_bus.h"
#include "project/systemd_user.h"

typedef struct _GDBusConnection GDBusConnection;

namespace vermilion {

// The guard's unit, and where its package puts it (M3.12).
inline constexpr const char* kGuardUnitName = "vermilion-guard.service";
inline constexpr const char* kPackagedGuardUnit = "/usr/lib/systemd/user/vermilion-guard.service";

// The record in state.ini that Vermilion turned linger on: [ide] guard_linger=ours. Without it,
// linger is the person's own choice and Vermilion never turns it off.
inline constexpr const char* kGuardLingerGroup = "ide";
inline constexpr const char* kGuardLingerKey = "guard_linger";
inline constexpr const char* kGuardLingerOurs = "ours";

// The REASON of a guard's path that a unit file cannot name: not absolute, not UTF-8, holding a
// quote, a backslash or a control character, which systemd refuses in a program's path, or ending
// in a space or holding a ".." part, which systemd reads otherwise in a condition.
inline constexpr const char* kGuardPathReason =
    "the guard's path cannot be written in a systemd unit file";

// The REASON of a guard's program that is not an executable regular file (a moved or deleted
// folder): systemd would start it every second for ever.
inline constexpr const char* kGuardProgramReason =
    "the guard's program is missing or cannot be run";
// The REASON of a guard's program on a drive that udisks mounted (an encrypted project's drive,
// say): the running guard would hold it busy, so it could never be locked.
inline constexpr const char* kGuardProgramOnADriveReason =
    "the guard's program is on a drive that udisks mounted";

// Whether `path` (made canonical as text) is under udisks' mount folders of `user`: /media/USER/
// or /run/media/USER/. Pure.
bool is_on_a_mounted_drive(const std::string& path, const std::string& user);

// The REASON of a guard that did not answer Ping within GuardInstallBuses::guard_wait_ms of its
// start.
inline constexpr const char* kGuardSilentReason = "the guard did not answer after it was started";
// How long the install waits for the started guard to answer.
inline constexpr int kGuardStartWaitMs = 5 * 1000;

// Where the install looks and writes.
struct GuardInstallPlaces {
    std::string packaged_unit = kPackagedGuardUnit; // used when it exists
    std::string unit_folder;   // where the IDE writes the unit without the package
    std::string guard_program; // the guard's program, the unit's ExecStart
    std::string state_path;    // state.ini, which keeps the linger record
    uid_t uid = 0;             // the person
    std::string lock_path;     // GuardInstallLock's file; empty: no lock
    int lock_wait_ms = kGuardInstallLockMs;
};

// The real places for `guard_program`, the guard beside the IDE: ~/.local/share/systemd/user,
// which the user manager searches, $XDG_STATE_HOME/vermilion/state.ini, getuid() as the uid, and
// guard_install_lock_path().
GuardInstallPlaces guard_install_places(const std::string& guard_program);

// The buses the install calls on, and how long each call may take. A null bus (none could be
// reached) makes the calls on it fail with kNoSystemdReason or kNoLogindReason.
struct GuardInstallBuses {
    GDBusConnection* user = nullptr;   // the person's user bus: the systemd user manager
    GDBusConnection* system = nullptr; // the system bus: logind (connect_system_bus())
    int timeout_ms = kSystemdTimeoutMs;
    int guard_wait_ms = kGuardStartWaitMs; // for the started guard's answer
};

// The guard's unit: its description, no start limit, an ExecCondition that `guard_program` may be
// run (so systemd skips a start once the program has gone, and does not repeat it: the guard then
// starts again with the next start asked for, an install's or a login's), `guard_program` as its
// ExecStart, quoted, restarted a second after any end, wanted by default.target; a % in the path is
// doubled in both places, as systemd's specifiers need, and no variable is expanded in either.
// kGuardPathReason for a path that a unit file cannot name. Pure.
Result<std::string> guard_unit_text(const std::string& guard_program);

// Whether `text` is a unit that guard_unit_text() writes, for any program: the IDE then wrote it
// and may remove it. Pure.
bool is_guard_unit_text(const std::string& text);

// How install_guard() starts the guard: StartUnit, which leaves a running guard as it is, or
// RestartUnit, which replaces it with the program on disk now.
enum class GuardStart { IfStopped, Restart };

// The start the IDE asks of install_guard() after GuardClient::ping(): Restart when the ping found
// a guard of another protocol version (kGuardVersionReason: an update replaced the program while
// the old one runs), else IfStopped.
GuardStart guard_start_after(const Status& ping);

// Installs the guard and starts it. When `places.packaged_unit` exists, the package's unit is
// used, and a unit of ours in `places.unit_folder` (its text exactly one guard_unit_text() writes)
// is removed, since it would shadow the package's; otherwise `places.guard_program` must be an
// executable regular file (else kGuardProgramReason) and not on a drive that udisks mounted (its
// real path; else kGuardProgramOnADriveReason), both before any call, and the unit is written into
// `places.unit_folder` (made with mode 0755, less the umask, where missing, and its missing
// parents with mode 0700, since no one else needs to read them; the file with mode 0644 through
// write_folder_file(), so a link there is replaced). Then the user manager is reloaded, the unit
// enabled, reloaded again and started: with RestartUnit when `start` says Restart or the unit file
// was there with another text (an update moved the program), else with StartUnit; then the install
// waits until the guard answers Ping on the user bus (asked again every 100 ms, at most
// `buses.guard_wait_ms`; else kGuardSilentReason), since StartUnit answers once the start is
// queued. Then linger: when the person's logind User has Linger off (or logind has no User of
// theirs, NoSuchUser: no session and no linger), state.ini records that
// Vermilion turns it on, then SetUserLinger(uid, true, false) does (polkit lets one's own linger be
// set without a password); a record that cannot be saved stops the install before linger changes, a
// refused call clears the record again, and one logind did not answer in time keeps it (logind
// may still turn linger on). When linger is already on, neither is touched. An error reads "Could
// not start Vermilion's guard: REASON" and stops the install where it failed: calling it again
// finishes it. Every call waits at most `buses.timeout_ms`: call it from a worker thread. It runs
// holding the lock at `places.lock_path` (else kGuardInstallBusyReason), as uninstall_guard() does.
Status install_guard(const GuardInstallBuses& buses, const GuardInstallPlaces& places,
                     GuardStart start = GuardStart::IfStopped);

// Undoes install_guard(): the unit stopped and disabled, the unit file in `places.unit_folder`
// removed only when its text is one guard_unit_text() writes (a unit the person changed stays),
// the manager reloaded; then linger turned off only when state.ini records that Vermilion turned
// it on, and the record cleared. A unit that is not there counts as stopped and disabled. An
// error reads "Could not stop Vermilion's guard: REASON" and stops it where it failed.
Status uninstall_guard(const GuardInstallBuses& buses, const GuardInstallPlaces& places);

} // namespace vermilion
