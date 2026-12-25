// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The mount table as /proc/self/mountinfo gives it: for each mount its device, its folder, its type
// and its options, so that an opened container is known to be mounted where and how Vermilion
// expects, and a name below an open container's mount point is known to lie inside it.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace vermilion {

// One line of the mount table (proc(5), /proc/PID/mountinfo), with the kernel's escapes read back
// ("\040" a space, "\011" a tab, "\012" a line feed, "\134" a backslash, "\054" a comma).
struct MountEntry {
    unsigned int mount_id = 0;              // the mount's ID (field 1), as statx() gives it
    unsigned int dev_major = 0;             // the device mounted (field 3, MAJ:MIN)
    unsigned int dev_minor = 0;             //
    std::string root;                       // the folder of that filesystem mounted (field 4)
    std::string mount_point;                // where it is mounted (field 5)
    std::vector<std::string> options;       // this mount's own options: "nosuid" (field 6)
    std::string fstype;                     // the filesystem's type: "ext4" (field 9)
    std::vector<std::string> super_options; // the filesystem's options (field 11)
};

// The REASON of "Could not open PATH: REASON" when the mount table cannot be read.
inline constexpr const char* kMountTableReason =
    "the system's mount table holds a line Vermilion cannot read";

// The mounts in the text of a mount table, in its order. Empty lines are skipped. A line that is
// not in the kernel's form (fields joined by single spaces: at least six, the optional fields, a
// "-", then exactly three; a device "MAJ:MIN" in decimal; an escape other than a backslash and
// three octal digits up to "\377") makes the whole table an error whose message is
// kMountTableReason, never a table without that line, so a mount on top is never missed.
Result<std::vector<MountEntry>> parse_mount_table(std::string_view text);

// The mount on top at `mount_point`: the last entry with exactly that mount point, since a later
// mount there hides those before it. Nothing when none is mounted there.
std::optional<MountEntry> mount_at(const std::vector<MountEntry>& table,
                                   std::string_view mount_point);

// The mount with the ID `mount_id`; nothing when there is none.
std::optional<MountEntry> mount_with_id(const std::vector<MountEntry>& table,
                                        unsigned int mount_id);

// The type, as the kernel names it in /proc/self/mountinfo ("ext4", "9p", "fuse.sshfs"), of the
// mount that the open file `fd` lies on (its mount ID from statx()). Unlike statfs()'s type number,
// which 9p takes from its server, no file server can choose it. An error with the system's reason,
// or kMountTableReason when the table cannot be read or does not hold that mount.
Result<std::string> mount_type_of(int fd);

// Whether `entry`'s own options (field 6, not the filesystem's) hold every one of `wanted`.
bool has_mount_options(const MountEntry& entry, const std::vector<std::string>& wanted);

} // namespace vermilion
