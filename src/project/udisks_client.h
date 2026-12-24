// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The udisks calls that attach, unlock, mount, grow, close and find an encrypted project's
// container, made on a D-Bus connection, with udisks' errors sorted into the few Vermilion tells
// apart.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"

typedef struct _GDBusConnection GDBusConnection;

namespace vermilion {

// A connection to the bus, and how long a call on it may wait for its answer.
struct UdisksBus {
    GDBusConnection* connection = nullptr;
    int timeout_ms = 0;
};

// How long a call may take before Vermilion stops waiting (Unlock runs argon2id at 1 GiB).
inline constexpr int kUdisksTimeoutMs = 120000;
// A call that waits for udisks' answer however long it takes (GDBus's G_MAXINT).
inline constexpr int kUdisksNoTimeout = std::numeric_limits<int>::max();
// How long the one call that may ask for an administrator's password waits: time to type it.
inline constexpr int kUdisksQuestionMs = 300000;

// The fixed places of the system bus's socket, the first that exists taken (/var/run is the old
// name of /run).
inline const std::vector<std::string> kSystemBusSockets = {"/run/dbus/system_bus_socket",
                                                           "/var/run/dbus/system_bus_socket"};

// The kinds of failure Vermilion tells apart, each with its REASON of "Could not open PATH: REASON"
// (or make, lock, grow).
enum class UdisksFailure {
    WrongPassword, // udisks' Failed saying "Incorrect passphrase" or "No key available":
                   // kLuksWrongKeyReason, the same words as cryptsetup's
    NotAuthorized, // udisks' NotAuthorized*: polkit allows it only at the screen
    Busy,          // a program uses a file in the project: DeviceBusy, or a Lock refused busy
    NoUdisks,      // no system bus, or no udisks on it
    TimedOut,      // no answer in time: udisks may still be doing it (kUdisksTimedOutReason)
    Other,         // anything else: "udisks' METHOD failed: udisks' own words"
};

inline constexpr const char* kUdisksNotAuthorizedReason =
    "encrypted projects need a session at this computer's screen";
// The question for an administrator's password was cancelled, or answered wrong too often.
inline constexpr const char* kUdisksDismissedReason =
    "this system asks for an administrator's password to open one, and it was not given";
inline constexpr const char* kUdisksBusyReason = "a program is still using a file in it";
inline constexpr const char* kNoUdisksReason =
    "encrypted projects need udisks, which is not running on this system";
inline constexpr const char* kUdisksTimedOutReason = "udisks did not answer in time";
// An answer of the wrong type, or a byte string that is not one path.
inline constexpr const char* kUdisksAnswerReason = "udisks gave an answer Vermilion cannot read";
// A password that is not UTF-8 without a NUL, which no D-Bus string can carry (Other).
inline constexpr const char* kUdisksTextReason = "the password is not valid UTF-8 text";

// The REASON when G_DBUS_DEBUG makes GDBus print the messages it sends, which would print the
// password or the recovery key. GLib reads it once, at its first D-Bus call, so only a new start
// without it helps.
inline constexpr const char* kDbusDebugReason =
    "G_DBUS_DEBUG is set to print D-Bus messages, which would print the password; start "
    "Vermilion without it";

// Whether G_DBUS_DEBUG's `value` (null when it is not set) makes GDBus print the messages it
// sends, read as GLib reads it: "message", "payload" or "all", in any case, alone or among
// others ("all,message" still prints, since payload prints the message too; "all,message,payload"
// does not).
bool dbus_debug_prints_messages(const char* value);

struct UdisksError {
    UdisksFailure failure = UdisksFailure::Other;
    std::string reason; // never a password or recovery key
    // NotAuthorized, but polkit would allow it if an administrator's password was given.
    bool can_ask = false;
};

// What a call gave: its value, or why it failed.
template <typename T>
class UdisksResult {
public:
    UdisksResult(T value) : value_(std::move(value)) {}
    UdisksResult(UdisksError error) : error_(std::move(error)) {}

    bool is_ok() const { return value_.has_value(); }
    explicit operator bool() const { return is_ok(); }
    // The value; the program stops when there is none.
    const T& value() const { return value_.value(); }
    T& value() { return value_.value(); }
    const UdisksError& error() const { return error_; }

private:
    std::optional<T> value_;
    UdisksError error_;
};

using UdisksStatus = UdisksResult<Unit>;

// A loop device and its file, as the guard finds the person's containers.
struct UdisksLoop {
    std::string object;       // ".../block_devices/loop0"
    std::string backing_file; // as the kernel names it; empty once the loop has gone
};

// udisks (org.freedesktop.UDisks2) on a bus connection. Objects are named by their D-Bus object
// paths as udisks gives them. Every call waits for its answer (at most kUdisksTimeoutMs; then
// TimedOut, while udisks may still be doing it) and passes auth.no_user_interaction, so polkit
// asks nothing, but for loop_setup(). GDBus connections may be used
// from any thread, so the IDE calls these from a worker thread; they touch no main loop. A
// password or recovery key goes only into the call that needs it: never into a message or a log.
class UdisksClient {
public:
    // A client on `connection`, which it keeps a reference to, whose calls wait at most
    // `timeout_ms` (the tests give a shorter time).
    explicit UdisksClient(GDBusConnection* connection, int timeout_ms = kUdisksTimeoutMs);

    // A client on a connection of its own to the system bus, so no other code can close it and a
    // lost bus ends nothing but these calls. The bus is reached at the first of `sockets` that
    // exists, never where DBUS_SYSTEM_BUS_ADDRESS says: a program of the same user could point
    // that at a fake udisks to catch the password (review 2, finding 8). NoUdisks when there is no
    // system bus.
    static UdisksResult<UdisksClient>
    system(const std::vector<std::string>& sockets = kSystemBusSockets);

    // Another client on the same connection, which it keeps one more reference to, whose calls
    // wait at most `timeout_ms` (kUdisksNoTimeout: until udisks answers).
    UdisksClient with_timeout(int timeout_ms) const;
    int timeout_ms() const { return timeout_ms_; }

    // Attaches the open file `fd` (it is passed, never its path) as a loop device, read-write,
    // with no-part-scan, so the kernel never looks for a partition table in it. The loop object.
    // udisks 2.12 allows this to an administrator alone: when it refuses the call but would take a
    // password, the call is made once more and the desktop asks for it (polkit), for as long as
    // kUdisksQuestionMs. An older udisks is never asked twice.
    UdisksResult<std::string> loop_setup(int fd) const;
    // Unlocks the LUKS device `encrypted` with `passphrase` (UTF-8). The cleartext object.
    UdisksResult<std::string> unlock(const std::string& encrypted,
                                     std::string_view passphrase) const;
    // Sets the file system label of `filesystem`.
    UdisksStatus set_label(const std::string& filesystem, const std::string& label) const;
    // Mounts `filesystem` where udisks chooses. The mount point.
    UdisksResult<std::string> mount(const std::string& filesystem) const;
    // Unmounts `filesystem`, not forced: Busy while a program uses a file in it.
    UdisksStatus unmount(const std::string& filesystem) const;
    // Locks `encrypted`: its cleartext device goes. Busy while a program still holds it (udisks'
    // Failed with the device "busy" in its words).
    UdisksStatus lock(const std::string& encrypted) const;
    // Detaches the loop device `loop`; while it is unlocked, only marks it to go at Lock. Refused
    // (NotAuthorized) once its file was renamed or deleted, and once it has gone.
    UdisksStatus delete_loop(const std::string& loop) const;
    // Sets whether the loop device `loop` detaches itself once nothing has it open. Set while it is
    // unlocked, it goes at Lock even if its file was renamed. Set while nothing holds it open
    // (before Unlock), it goes at once (24.04, 26.04, 26.10).
    UdisksStatus set_autoclear(const std::string& loop, bool value) const;
    // Makes an ext4 file system on `block`, labelled `label`, with the UUID `uuid` (mkfs.ext4 -U;
    // Vermilion gives one derived from the container's, by which gvfs names its notes of the
    // drive's files), its root folder owned by the caller.
    UdisksStatus format_ext4(const std::string& block, const std::string& label,
                             const std::string& uuid) const;
    // Resizes the LUKS device `encrypted` to `size` bytes (0: all its loop device holds, which
    // udisks refreshes first), proved by `passphrase`.
    UdisksStatus resize_encrypted(const std::string& encrypted, std::uint64_t size,
                                  std::string_view passphrase) const;
    // Resizes the mounted `filesystem` to `size` bytes (0: all its device holds).
    UdisksStatus resize_filesystem(const std::string& filesystem, std::uint64_t size) const;

    // Properties. Byte strings (Device, BackingFile, MountPoints) must end in their one NUL,
    // else kUdisksAnswerReason.
    UdisksResult<std::string> id_type(const std::string& block) const; // "ext4"
    // The UUID of the file system on `block`; empty when udisks knows of none.
    UdisksResult<std::string> id_uuid(const std::string& block) const;
    UdisksResult<dev_t> device_number(const std::string& block) const; // makedev(252, 0)
    UdisksResult<std::string> device(const std::string& block) const;  // "/dev/dm-0"
    // The loop's file, as the kernel names it; empty once the loop has gone (its object stays).
    UdisksResult<std::string> backing_file(const std::string& loop) const;
    // The mount points of the file system on `block`, from all of udisks' objects at once: none
    // when `block` holds no file system udisks knows (no Filesystem interface: random bytes, LVM,
    // swap, another LUKS) or has gone.
    UdisksResult<std::vector<std::string>> mount_points(const std::string& block) const;

    // The loop objects whose backing file is `path` (as the kernel gives it: links resolved), from
    // all of udisks' objects at once. A loop whose BackingFile is not one path is not counted.
    UdisksResult<std::vector<std::string>> loops_with_backing_file(const std::string& path) const;
    // The unlocked containers of Vermilion's whose digits are `digits`, whatever their files are
    // called now: each block whose IdUUID, the LUKS UUID, begins with them, with a cleartext device
    // whose IdUUID is container_fs_uuid() of it.
    UdisksResult<std::vector<std::string>> unlocked_containers(const std::string& digits) const;
    // Whether the encrypted device `encrypted`, unlocked as `cleartext`, is a container of
    // Vermilion's, by that pair of UUIDs, which no rename changes: its LUKS UUID; empty when not.
    UdisksResult<std::string> container_uuid(const std::string& encrypted,
                                             const std::string& cleartext) const;
    // The cleartext object of the unlocked `encrypted` device; nothing while it is locked.
    UdisksResult<std::optional<std::string>> cleartext_of(const std::string& encrypted) const;

    // The guard's calls (udisks_guard.cpp). Unmounts `filesystem` by force, which udisks does
    // lazily (MNT_DETACH): nothing new can reach it, the programs that hold it keep what they have
    // open, and its device stays busy until they let go.
    UdisksStatus force_unmount(const std::string& filesystem) const;
    // The cleartext device of every unlocked encrypted device, by that device, from all of udisks'
    // objects at once.
    UdisksResult<std::map<std::string, std::string>> cleartexts() const;
    // The loop devices that `uid` attached, with their files, from all of udisks' objects at once.
    // A loop whose BackingFile is not one path is not counted.
    UdisksResult<std::vector<UdisksLoop>> loops_of_user(uid_t uid) const;
    // The file system that udisks shows mounted at `mount_point`; nothing when none is.
    UdisksResult<std::optional<std::string>>
    filesystem_mounted_at(const std::string& mount_point) const;
    // Whether udisks lists the object `object` now, from all of its objects at once.
    UdisksResult<bool> lists(const std::string& object) const;

private:
    struct Unref {
        void operator()(GDBusConnection* connection) const;
    };
    UdisksBus bus() const { return {connection_.get(), timeout_ms_}; }

    std::unique_ptr<GDBusConnection, Unref> connection_;
    int timeout_ms_ = kUdisksTimeoutMs;
};

} // namespace vermilion
