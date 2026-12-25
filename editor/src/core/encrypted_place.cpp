// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Whether a path lies inside an open encrypted project: the device the path is on, then what the
// kernel shows of that device under /sys and in the mount table, which any user may read.

#include "core/encrypted_place.h"

#include <glib.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

#include <cerrno>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

#include "core/mount_table.h"

namespace vermilion {

namespace {

constexpr std::string_view kCryptPrefix = "CRYPT-LUKS2-";
constexpr std::string_view kDeleted = " (deleted)";
constexpr std::string_view kSuffix = ".madder";
constexpr std::size_t kDigits = 8;

// Whether `text` ends with `end`.
bool ends_with(std::string_view text, std::string_view end) {
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

// The whole text of a small file, or nothing when it cannot be read.
std::optional<std::string> read_text(const std::string& path) {
    g_autofree char* text = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &text, &length, nullptr)) {
        return std::nullopt;
    }
    return std::string(text, length);
}

// The eight digits after kCryptPrefix in the UUID cryptsetup gives a LUKS2 device ("CRYPT-LUKS2-" +
// its LUKS UUID without dashes + "-" + the device's name), in lower case; an empty string when
// they are not eight hexadecimal digits.
std::string luks_digits(std::string_view dm_uuid) {
    if (dm_uuid.size() < kCryptPrefix.size() + kDigits) {
        return "";
    }
    std::string digits(dm_uuid.substr(kCryptPrefix.size(), kDigits));
    for (char& c : digits) {
        if (!g_ascii_isxdigit(c)) {
            return "";
        }
        c = g_ascii_tolower(c);
    }
    return digits;
}

// The names in the folder `folder` (none when it cannot be read).
std::vector<std::string> names_in(const std::string& folder) {
    std::vector<std::string> names;
    g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
    while (const char* name = dir != nullptr ? g_dir_read_name(dir) : nullptr) {
        names.emplace_back(name);
    }
    return names;
}

// The name of the one loop device ("loop0") under `device`/slaves, or an empty string when there
// is none, another device, or more than one.
std::string only_loop_below(const std::string& device) {
    const std::vector<std::string> names = names_in(device + "/slaves");
    if (names.size() != 1 || names[0].compare(0, 4, "loop") != 0 || names[0].size() == 4 ||
        names[0].find_first_not_of("0123456789", 4) != std::string::npos) {
        return "";
    }
    return names[0];
}

// The file of the loop device whose folder under /sys is `loop`, as the kernel names it, without
// the line feed and the " (deleted)" it adds once the file is gone; empty when it cannot be read.
std::string loop_file(const std::string& loop) {
    std::string file = read_text(loop + "/loop/backing_file").value_or("");
    if (ends_with(file, "\n")) {
        file.pop_back();
    }
    if (ends_with(file, kDeleted)) {
        file.resize(file.size() - kDeleted.size());
    }
    return file;
}

// The folder under /sys of the block device `dev_major`:`dev_minor`.
std::string block_folder(const KernelView& kernel, unsigned int dev_major, unsigned int dev_minor) {
    return kernel.sys + "/dev/block/" + std::to_string(dev_major) + ":" + std::to_string(dev_minor);
}

// How many steps down the walk below takes from the first device, each from a device to one it
// rests on: a device of slaves/, or the device that holds a loop device's file. Disk images kept
// inside one another and the device-mapper stacks of a system's own disk (LVM on LUKS on a
// partition: two steps, judged again at each image) stay well within it; a longer chain counts as
// inside.
constexpr int kDeviceSteps = 8;

// How many links a walk by name follows at most: the kernel's own limit for one name (40).
constexpr int kMaxLinks = 40;

std::optional<EncryptedPlace> named_place(const std::string& path, const KernelView& kernel,
                                          int steps, bool* table_read);

// The mount table as this process sees it (`kernel.mountinfo`), or nothing when it cannot be read.
std::optional<std::vector<MountEntry>> read_mount_table(const KernelView& kernel);

// Whether `name` is `digits`, or those followed by a number: the folder udisks mounts a project
// at, and the one it takes when that name is taken ("0f3a7c1e", "0f3a7c1e1").
bool is_project_folder(std::string_view name, std::string_view digits) {
    return name.substr(0, digits.size()) == digits &&
           name.find_first_not_of("0123456789", digits.size()) == std::string_view::npos;
}

// Whether `place`, LUKS2 on one loop device, whose device's folder under /sys is `device`, is a
// project of Madder IDE's: its file is named as one, or it is mounted at its digits (a project
// renamed while it is open, review 2, finding 1). Nothing when that cannot be told: the file, the
// device's numbers or the mount table cannot be read.
std::optional<bool> is_vermilions(const EncryptedPlace& place, const std::string& device,
                                  const KernelView& kernel) {
    if (place.container.empty()) {
        return std::nullopt;
    }
    if (place.digits.empty()) {
        return false; // cryptsetup gives every LUKS2 device its whole UUID
    }
    if (ends_with(place.container, kSuffix)) {
        return true;
    }
    const std::optional<std::string> numbers = read_text(device + "/dev"); // "252:0"
    const std::optional<std::vector<MountEntry>> table = read_mount_table(kernel);
    if (!numbers || !table) {
        return std::nullopt;
    }
    for (const MountEntry& mount : *table) {
        const std::string mounted =
            std::to_string(mount.dev_major) + ":" + std::to_string(mount.dev_minor) + "\n";
        const std::string_view point = mount.mount_point;
        if (mounted == *numbers &&
            is_project_folder(point.substr(point.rfind('/') + 1), place.digits)) {
            return true;
        }
    }
    return false;
}

// The open encrypted container that the device whose folder under /sys is `device` rests on,
// `steps` steps down at most (pass 3, P-2: a disk image kept inside an open project, attached and
// mounted, holds the project's bytes on a device of its own). LUKS2 on exactly one loop device is
// the container itself when it is Vermilion's (is_vermilions()), and counts as it, with no file,
// when that cannot be told. Else a loop device is judged by its file, by that file's name in the
// mount table (the kernel's name holds no link), or by stat() when the table cannot be read; and
// a device that rests on others (device-mapper: LVM, LUKS1, a LUKS2 on a disk, or one on a loop
// device that is not Vermilion's; RAID) by each of them. A device that rests on nothing is no
// container. Inside, with an empty place, when the steps run out with more below, or a loop
// device's file cannot be read.
std::optional<EncryptedPlace> device_place(const std::string& device, const KernelView& kernel,
                                           int steps);

// The place of `path` by stat(), links followed, as encrypted_place(path) gives it.
std::optional<EncryptedPlace> stat_place(const std::string& path, const KernelView& kernel,
                                         int steps) {
    std::string at = path;
    struct stat st;
    while (::stat(at.c_str(), &st) != 0) {
        if (errno != ENOENT && errno != ENOTDIR) {
            return std::nullopt;
        }
        g_autofree char* above = g_path_get_dirname(at.c_str());
        if (at == above) {
            return std::nullopt;
        }
        at = above;
    }
    return device_place(block_folder(kernel, major(st.st_dev), minor(st.st_dev)), kernel, steps);
}

std::optional<EncryptedPlace> device_place(const std::string& device, const KernelView& kernel,
                                           int steps) {
    const std::optional<std::string> dm_uuid = read_text(device + "/dm/uuid");
    const bool luks2 = dm_uuid && dm_uuid->compare(0, kCryptPrefix.size(), kCryptPrefix) == 0;
    const std::string loop = luks2 ? only_loop_below(device) : "";
    if (!loop.empty()) {
        EncryptedPlace place{loop_file(kernel.sys + "/block/" + loop), luks_digits(*dm_uuid)};
        const std::optional<bool> ours = is_vermilions(place, device, kernel);
        if (!ours) {
            place.container.clear();
        }
        if (ours.value_or(true)) {
            return place;
        } // else someone's own image, or a home kept in one: judged by where its file lies
    }
    const bool is_loop = g_file_test((device + "/loop").c_str(), G_FILE_TEST_IS_DIR);
    const std::string file = is_loop ? loop_file(device) : "";
    const std::vector<std::string> below = names_in(device + "/slaves");
    if (!is_loop && below.empty()) {
        return std::nullopt;
    }
    if (steps == 0 || (is_loop && file.empty())) {
        return EncryptedPlace{};
    }
    if (is_loop) {
        bool table_read = false;
        std::optional<EncryptedPlace> place = named_place(file, kernel, steps - 1, &table_read);
        if (place || table_read) {
            return place;
        }
        return stat_place(file, kernel, steps - 1);
    }
    for (const std::string& name : below) {
        if (std::optional<EncryptedPlace> place =
                device_place(device + "/slaves/" + name, kernel, steps - 1)) {
            return place;
        }
    }
    return std::nullopt;
}

std::optional<std::vector<MountEntry>> read_mount_table(const KernelView& kernel) {
    const std::optional<std::string> text = read_text(kernel.mountinfo);
    if (!text) {
        return std::nullopt;
    }
    Result<std::vector<MountEntry>> table = parse_mount_table(*text);
    if (!table) {
        return std::nullopt;
    }
    return std::move(table.value());
}

// The place of `name` by `table`: the container of a mount whose point is `name` or a folder above
// it, `name` taken as text. "." and ".." are read as text, and "//" inside or at the end made one
// "/"; GLib keeps two leading slashes (POSIX leaves "//" to the system), which Linux reads as one
// (pass 3, P-1).
std::optional<EncryptedPlace> place_in_table(const std::string& path,
                                             const std::vector<MountEntry>& table,
                                             const KernelView& kernel, int steps) {
    g_autofree char* named = g_canonicalize_filename(path.c_str(), "/");
    const std::string_view name =
        std::string_view(named).substr(g_str_has_prefix(named, "//") ? 1 : 0);
    for (const MountEntry& mount : table) {
        const std::string& point = mount.mount_point;
        const bool below =
            name.substr(0, point.size()) == point &&
            (name.size() == point.size() || point == "/" || name[point.size()] == '/');
        std::optional<EncryptedPlace> place =
            below ? device_place(block_folder(kernel, mount.dev_major, mount.dev_minor), kernel,
                                 steps)
                  : std::nullopt;
        if (place) {
            return place;
        }
    }
    return std::nullopt;
}

// The place of `path` by its name in the mount table, taken as text (see place_in_table());
// `table_read` (may be null) says whether the table could be read.
std::optional<EncryptedPlace> named_place(const std::string& path, const KernelView& kernel,
                                          int steps, bool* table_read) {
    if (!g_path_is_absolute(path.c_str())) {
        return std::nullopt;
    }
    const std::optional<std::vector<MountEntry>> table = read_mount_table(kernel);
    if (!table) {
        return std::nullopt;
    }
    if (table_read != nullptr) {
        *table_read = true;
    }
    return place_in_table(path, *table, kernel, steps);
}

// The names of `path` between its slashes, put on `names` so that the first is last.
void push_names(const std::string& path, std::vector<std::string>& names) {
    g_auto(GStrv) parts = g_strsplit(path.c_str(), "/", -1);
    const guint count = g_strv_length(parts);
    for (guint i = count; i > 0; --i) {
        if (parts[i - 1][0] != '\0') {
            names.emplace_back(parts[i - 1]);
        }
    }
}

// The place of `path` with its links followed one at a time, as the kernel follows them (pass 3,
// P-1): each link on the way, and the name that the walk ends at, is judged by its name in
// `table`. So /proc/self/root/..., /proc/PID/cwd/..., /dev/fd/N/... and a name through a person's
// own link to a project's mount point count as the name they lead to. The walk ends at a name it
// cannot look at (missing, below a folder that cannot be searched, or what a link in /proc gives
// that is no file, such as "pipe:[N]"), judged as it was named so far, or after kMaxLinks links,
// with nothing.
std::optional<EncryptedPlace> walked_place(const std::string& path,
                                           const std::vector<MountEntry>& table,
                                           const KernelView& kernel, int steps) {
    std::string done; // the names followed so far, no link among them; empty for "/"
    std::vector<std::string> names;
    push_names(path, names);
    int links = 0;
    while (!names.empty()) {
        const std::string name = std::move(names.back());
        names.pop_back();
        if (name == ".") {
            continue;
        }
        if (name == "..") {
            const std::size_t slash = done.rfind('/');
            done.resize(slash == std::string::npos ? 0 : slash);
            continue;
        }
        std::string next = done + "/" + name;
        struct stat st;
        if (::lstat(next.c_str(), &st) != 0) {
            // With no link followed yet, `next` begins the text already judged: nothing new.
            return links > 0 ? place_in_table(next, table, kernel, steps) : std::nullopt;
        }
        if (!S_ISLNK(st.st_mode)) {
            done = std::move(next);
            continue;
        }
        if (std::optional<EncryptedPlace> place = place_in_table(next, table, kernel, steps)) {
            return place;
        }
        g_autofree char* target = g_file_read_link(next.c_str(), nullptr);
        if (target == nullptr || ++links > kMaxLinks) {
            return std::nullopt;
        }
        if (target[0] == '/') {
            done.clear();
        }
        push_names(target, names);
    }
    if (links == 0) {
        return std::nullopt; // the text already judged
    }
    return place_in_table(done.empty() ? "/" : done, table, kernel, steps);
}

// The place of `path` by its name as encrypted_place_by_name() gives it: as text, then walked.
std::optional<EncryptedPlace> name_place(const std::string& path, const KernelView& kernel) {
    if (!g_path_is_absolute(path.c_str())) {
        return std::nullopt;
    }
    const std::optional<std::vector<MountEntry>> table = read_mount_table(kernel);
    if (!table) {
        return std::nullopt;
    }
    if (std::optional<EncryptedPlace> place = place_in_table(path, *table, kernel, kDeviceSteps)) {
        return place;
    }
    return walked_place(path, *table, kernel, kDeviceSteps);
}

} // namespace

bool EncryptedPlace::is_project() const {
    return !digits.empty() && !container.empty();
}

std::optional<EncryptedPlace> encrypted_place(unsigned int dev_major, unsigned int dev_minor,
                                              const KernelView& kernel) {
    return device_place(block_folder(kernel, dev_major, dev_minor), kernel, kDeviceSteps);
}

std::optional<EncryptedPlace> encrypted_place_by_name(const std::string& path,
                                                      const KernelView& kernel) {
    return name_place(path, kernel);
}

std::optional<EncryptedPlace> encrypted_place(const std::string& path, const KernelView& kernel) {
    std::optional<EncryptedPlace> named = name_place(path, kernel);
    if (named) {
        return named;
    }
    return stat_place(path, kernel, kDeviceSteps);
}

} // namespace vermilion
