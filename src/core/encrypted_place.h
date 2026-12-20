// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Whether a path lies inside an open encrypted project, or another open LUKS2 disk image: the
// device the path is on, then what the kernel shows of that device under /sys, which any user may
// read.

#pragma once

#include <optional>
#include <string>

namespace vermilion {

// Where the kernel shows its devices, and its mounts as this process sees them.
inline constexpr const char* kSysRoot = "/sys";
inline constexpr const char* kMountInfo = "/proc/self/mountinfo";

// Where the place check reads what the kernel shows, which any user may read; the tests give fakes.
struct KernelView {
    std::string sys = kSysRoot;
    std::string mountinfo = kMountInfo;
};

// The open encrypted container that a path lies inside: an encrypted project, or a LUKS2 disk image
// that Vermilion did not open.
struct EncryptedPlace {
    // The loop device's file, as the kernel gives it; empty if unreadable, or when the chain of
    // devices below the path's was too long to follow (then digits is empty too).
    std::string container;
    std::string digits; // the first eight digits of its LUKS UUID, which name a project

    // Whether the container is named as Vermilion names its projects: a .pvp file, with digits.
    bool is_project() const;

    bool operator==(const EncryptedPlace& other) const {
        return container == other.container && digits == other.digits;
    }
};

// The open encrypted container on the block device `dev_major`:`dev_minor`, or nothing. Under
// `kernel.sys`/dev/block/MAJ:MIN, the device mapper's UUID (dm/uuid) begins with "CRYPT-LUKS2-",
// and the device rests on exactly one other (slaves/), a loop device "loopN". That is enough,
// whatever the loop device's file is named (review 2, finding 1: the kernel's name follows a
// rename, so an open project renamed to "a.img" is still one). The place gives that file
// (`kernel.sys`/block/loopN/loop/backing_file, without the line feed and without the " (deleted)"
// that the kernel adds once the file is gone; empty when it cannot be read) and the eight
// hexadecimal digits that follow the prefix, in lower case (empty when they are not).
// Else the device is judged by what it rests on (pass 3, P-2: a disk image kept inside an open
// project, attached and mounted, has a device of its own whose bytes are the project's): a loop
// device by its file, by that file's name in the mount table (`kernel.mountinfo`; the kernel's
// name holds no link), or by stat() as below when the table cannot be read; a device-mapper or
// RAID device (LVM, LUKS1, LUKS2 on a disk) by each device of its slaves/; so on, eight steps
// down at most. When the steps run out with more below, or a loop device's file cannot be read,
// the device counts as inside, with an empty place. Anything else means nothing: an encrypted USB
// stick rests on a disk, not on a loop device, and its files open as any other. It reads small
// files and folders of `kernel.sys`, which are in memory, and the mount table once for each loop
// device on the way, and never waits.
std::optional<EncryptedPlace> encrypted_place(unsigned int dev_major, unsigned int dev_minor,
                                              const KernelView& kernel = {});

// The open encrypted container (as above) mounted at a folder that holds `path` by its name (review
// 2, finding 3): `path`, absolute, with "." and ".." read as text, doubled slashes read as one
// (a leading "//" too) and no link followed, is a mount point of that container's device in the
// mount table (`kernel.mountinfo`) or lies below one. So a name inside an open project counts as
// inside even where a link inside it leads out, or where stat() of it fails (a loop of links, a
// folder that cannot be searched, a damaged inode): such a file cannot be opened anyway, and no
// name of it is recorded. Else the same is asked of each link on the way to `path`, its links
// followed one at a time as the kernel follows them, and of the name that walk ends at (pass 3,
// P-1): /proc/self/root/..., /proc/PID/cwd/..., /dev/fd/N/... and a name through a person's own
// link to the mount point name what they lead to. The walk ends at a name it cannot look at
// (missing, below a folder that cannot be searched, or what a link in /proc gives that is no
// file, such as "pipe:[N]"), judged as named so far, or after 40 links, with nothing. Nothing when
// the table cannot be read. One read of the table, one lstat() for each name on the way, then the
// reads above for each mount that holds a name.
std::optional<EncryptedPlace> encrypted_place_by_name(const std::string& path,
                                                      const KernelView& kernel = {});

// The open encrypted container that `path` lies inside, or nothing: by its name, as above; else
// as stat() sees it, links followed, by the device that stat() gives, as above. A path that is
// not there (no such file, or a name below a file) is judged by the nearest folder above it that
// is, so a file about to be made inside a project counts as inside. Any other failure of stat()
// means nothing. One stat() for each missing level of the path, then the reads above.
std::optional<EncryptedPlace> encrypted_place(const std::string& path,
                                              const KernelView& kernel = {});

} // namespace vermilion
