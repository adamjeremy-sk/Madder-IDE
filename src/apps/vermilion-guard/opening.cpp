// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One opening of a container: its number read from /sys, and udisks asked whether it is still
// there.

#include "apps/vermilion-guard/opening.h"

#include <glib.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

#include <algorithm>

namespace vermilion {

namespace {

std::uint64_t read_number(const std::string& file) {
    g_autofree char* text = nullptr;
    if (!g_file_get_contents(file.c_str(), &text, nullptr, nullptr)) {
        return 0;
    }
    return g_ascii_strtoull(text, nullptr, 10);
}

} // namespace

std::uint64_t opening_number(dev_t device, const std::string& sys) {
    return read_number(sys + "/dev/block/" + std::to_string(major(device)) + ":" +
                       std::to_string(minor(device)) + "/diskseq");
}

std::uint64_t newest_opening_number(const std::string& sys) {
    std::uint64_t newest = 0;
    g_autoptr(GDir) disks = g_dir_open((sys + "/block").c_str(), 0, nullptr);
    while (const char* disk = disks != nullptr ? g_dir_read_name(disks) : nullptr) {
        newest = std::max(newest, read_number(sys + "/block/" + disk + "/diskseq"));
    }
    return newest;
}

std::uint64_t opening_number_of(const UdisksClient& udisks, const std::string& cleartext) {
    const UdisksResult<dev_t> device = udisks.device_number(cleartext);
    return device ? opening_number(device.value()) : 0;
}

bool is_container_backing(const std::string& backing, const GuardContainer& container) {
    if (backing.empty()) {
        return false;
    }
    if (backing == container.file + " (deleted)") {
        return true;
    }
    if (container.device == 0 && container.inode == 0) {
        return backing == container.file; // udisks' own name for it: nothing is looked at
    }
    // The kernel names a deleted file with the links of its folder resolved.
    g_autofree char* folder = g_path_get_dirname(container.file.c_str());
    g_autofree char* name = g_path_get_basename(container.file.c_str());
    g_autofree char* real = ::realpath(folder, nullptr);
    if (real != nullptr && backing == std::string(real) + "/" + name + " (deleted)") {
        return true;
    }
    struct stat info {};
    return !backing.empty() && ::stat(backing.c_str(), &info) == 0 &&
           static_cast<std::uint64_t>(info.st_dev) == container.device &&
           static_cast<std::uint64_t>(info.st_ino) == container.inode;
}

UdisksResult<bool> is_still_open(const UdisksClient& udisks, const GuardContainer& container,
                                 const OpeningNumber& number) {
    const UdisksResult<std::optional<std::string>> now = udisks.cleartext_of(container.loop);
    if (!now) {
        return now.error();
    }
    if (container.cleartext.empty() || now.value() != container.cleartext) {
        return false;
    }
    const std::uint64_t is = container.opening != 0 ? number(udisks, container.cleartext) : 0;
    if (is != 0) {
        return is == container.opening;
    }
    const UdisksResult<std::string> uuid = udisks.id_uuid(container.cleartext);
    if (uuid && uuid.value() == container.fs_uuid) {
        return true;
    }
    const UdisksResult<std::string> backing = udisks.backing_file(container.loop);
    if (backing && is_container_backing(backing.value(), container)) {
        return true;
    }
    return uuid && backing ? UdisksResult<bool>(false)
                           : UdisksResult<bool>(uuid ? backing.error() : uuid.error());
}

bool is_claimed(const GuardContainer& found, const std::vector<GuardContainer>& open) {
    return std::any_of(open.begin(), open.end(), [&](const GuardContainer& each) {
        const bool numbered = each.opening != 0 && found.opening != 0;
        return each.loop == found.loop && each.cleartext == found.cleartext &&
               (numbered ? each.opening == found.opening
                         : each.digits == found.digits && each.fs_uuid == found.fs_uuid);
    });
}

} // namespace vermilion
