// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What is mounted inside an encrypted project's drive, and the loop devices whose files are in it:
// each keeps the drive busy with no process holding it, so the lock undoes each one first.

#pragma once

#include <sys/types.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/mount_table.h"
#include "project/udisks_client.h"

namespace madder {

// Whether `path` is `folder` or lies inside it, comparing whole folder names: "/a/b" lies inside
// "/a", "/ab" does not.
bool path_is_inside(std::string_view path, std::string_view folder);

// Whether `entry` is a FUSE mount (type "fuse", "fuseblk" or "fuse." and more) made by `uid` (its
// file system's option user_id=UID), which fusermount lets that person unmount.
bool is_own_fuse(const vermilion::MountEntry& entry, uid_t uid);

// The mounts of `table` that keep the drive busy: those on a folder inside one of `drive_points`
// (but not the drive's own mount at one of them), and every mount of the drive's `device` at
// another place (a bind mount). Pure. The deepest mount point comes first, and at one place the
// later mount, which is on top.
std::vector<vermilion::MountEntry> mounts_inside(const std::vector<vermilion::MountEntry>& table,
                                                 const std::vector<std::string>& drive_points,
                                                 dev_t device);

// How a mount inside the drive is undone.
enum class InnerKind {
    Udisks,  // a file system udisks mounted there: Unmount, then by force (lazily)
    Fuse,    // the person's FUSE mount: fusermount -u, then -u -z (lazily)
    Loop,    // a loop device of the person whose file is in the drive: marked to go by itself, its
             // file system unmounted (then by force), locked when it is encrypted, and the loop
             // detached; undone too once it has gone (no file, or no longer listed)
    Foreign, // anything else (another account's, the drive mounted again elsewhere): Madder
             // cannot undo it
};

// One thing mounted inside the drive.
struct InnerMount {
    InnerKind kind = InnerKind::Foreign;
    std::string mount_point; // where it is mounted; for a loop, its file system's first, or empty
    std::string object;      // udisks' file system (Udisks), or the loop device (Loop)
    dev_t device = 0;        // the device of its file system, for the look at the drive's holders
};

// What is mounted inside the drive (blocking: it asks udisks): each of mounts_inside() as udisks'
// file system mounted there, else the person's FUSE mount, else Foreign; then each loop device that
// `uid` attached whose file lies inside one of `drive_points` (Loop), with its file system (its
// cleartext device when it is encrypted and unlocked, else the loop itself).
UdisksResult<std::vector<InnerMount>>
find_inner_mounts(const UdisksClient& udisks, const std::vector<vermilion::MountEntry>& table,
                  const std::vector<std::string>& drive_points, dev_t device, uid_t uid);

// Unmounts the person's FUSE mount at a place, lazily or not; whether it went.
using FuseUnmount = std::function<bool(const std::string& mount_point, bool lazy)>;

// Undoes each of `inner` in its order (blocking): what could not be undone, Foreign ones always.
std::vector<InnerMount> undo_inner_mounts(const UdisksClient& udisks,
                                          const FuseUnmount& fuse_unmount,
                                          const std::vector<InnerMount>& inner);

// Runs fusermount3 -u (or fusermount -u), with -z when `lazy`, on `mount_point`: the program found
// on the PATH, else in /usr/bin, run as a command with no shell. Whether it exited with 0.
bool run_fusermount(const std::string& mount_point, bool lazy);

} // namespace madder
