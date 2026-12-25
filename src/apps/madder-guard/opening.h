// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One opening of a container, from its unlock to its lock: what tells it from every other, also
// from a later one of the same project on the same devices, and whether it is still there.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/encrypted_place.h"
#include "project/guard_protocol.h"
#include "project/udisks_client.h"

namespace madder {

// The number of the opening whose cleartext device is `device`: the kernel's sequence number of
// that device (`sys`/dev/block/MAJ:MIN/diskseq), which it gives to each new disk and never again
// until the computer restarts; an unlock makes a new disk, whatever its name and numbers. 0 when
// there is none to read (the device has gone, a kernel before 5.15). It reads memory, never a disk.
std::uint64_t opening_number(dev_t device, const std::string& sys = vermilion::kSysRoot);

// The highest number a disk of `sys` has now: an opening with a higher one came later. 0: unknown.
std::uint64_t newest_opening_number(const std::string& sys = vermilion::kSysRoot);

// opening_number() of udisks' block object `cleartext` (blocking); a parameter of what follows, so
// that tests give a fake.
using OpeningNumber =
    std::function<std::uint64_t(const UdisksClient& udisks, const std::string& cleartext)>;
std::uint64_t opening_number_of(const UdisksClient& udisks, const std::string& cleartext);

// Whether the loop's file `backing`, as udisks gives it, is the container file of `container`:
// stat() finds the registered device and inode there; or the file was deleted while open and
// `backing` is the registered path, or that path with its folder's links resolved (the kernel's
// own name for it), followed by " (deleted)"; or, for a container known without its device and
// inode (0, as the login check gives it), `backing` is its path exactly, or that path followed by
// " (deleted)", and no file is looked at.
bool is_container_backing(const std::string& backing, const GuardContainer& container);

// Whether the opening `container` is still there (blocking): its loop still has its cleartext
// device unlocked over it, and that device has the opening's number. Where either number is not
// known, the loop's file must be the container's or the file system have its UUID (a file renamed
// while it is open has only the second, R3-6). False: it was locked, and what may be open by those
// names now is another opening, no business of the lock that asks (R4-1). An error when udisks
// cannot be asked, which is never taken as locked.
UdisksResult<bool> is_still_open(const UdisksClient& udisks, const GuardContainer& container,
                                 const OpeningNumber& number = opening_number_of);

// Whether `found` is one of `open`, by what is known of both and without looking at a file: the
// same loop and cleartext device, and the same number, or where either is not known the same digits
// and file system UUID.
bool is_claimed(const GuardContainer& found, const std::vector<GuardContainer>& open);

} // namespace madder
