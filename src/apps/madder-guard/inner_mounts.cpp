// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The mounts inside a drive, found in the mount table and through udisks, and undone.

#include "apps/madder-guard/inner_mounts.h"

#include <gio/gio.h>
#include <sys/sysmacros.h>

#include <algorithm>

namespace madder {
namespace {

std::size_t depth(const std::string& path) {
    return static_cast<std::size_t>(std::count(path.begin(), path.end(), '/'));
}

bool inside_any(std::string_view path, const std::vector<std::string>& folders, bool or_equal) {
    return std::any_of(folders.begin(), folders.end(), [&](const std::string& folder) {
        return path_is_inside(path, folder) && (or_equal || path != folder);
    });
}

// Unmounts the file system `object`, by force when it is busy.
bool unmount_any_way(const UdisksClient& udisks, const std::string& object) {
    return udisks.unmount(object).is_ok() || udisks.force_unmount(object).is_ok();
}

// Unmounts the file system of the loop device `loop`, locks the loop when it is encrypted, and
// then detaches the loop.
// Whether the loop device `loop` has gone: udisks lists it no more, or it holds no file (udisks
// keeps the object of a loop that the kernel detached).
bool loop_gone(const UdisksClient& udisks, const std::string& loop) {
    const UdisksResult<bool> listed = udisks.lists(loop);
    const UdisksResult<std::string> file = udisks.backing_file(loop);
    return (listed && !listed.value()) || (file && file.value().empty());
}

bool undo_loop(const UdisksClient& udisks, const std::string& loop) {
    if (loop_gone(udisks, loop)) {
        return true;
    }
    // Marked to go by itself first, while udisks still manages it: after the drive is unmounted
    // by force, udisks lets go of a loop whose file was in it, and no longer lets the person
    // detach it.
    udisks.set_autoclear(loop, true);
    const UdisksResult<std::optional<std::string>> clear = udisks.cleartext_of(loop);
    const std::string system = clear && clear.value() ? *clear.value() : loop;
    const UdisksResult<std::vector<std::string>> points = udisks.mount_points(system);
    if (!clear || !points) {
        return loop_gone(udisks, loop);
    }
    if (!points.value().empty() && !unmount_any_way(udisks, system)) {
        return false;
    }
    if (clear.value() && !udisks.lock(loop).is_ok()) {
        return loop_gone(udisks, loop);
    }
    // A refused Delete of a loop that went by itself (at the Lock, or since) is no failure.
    return udisks.delete_loop(loop).is_ok() || loop_gone(udisks, loop);
}

// How long fusermount may take: its unmount can wait for a FUSE program that does not answer.
constexpr int kFusermountMs = 1500;

// Whether `run`, a program this process started, ends with success within `ms`; else it is ended.
bool ends_well(GSubprocess* run, int ms) {
    struct Wait {
        bool ended = false;
        bool well = false;
    } wait;
    GMainContext* context = g_main_context_new();
    g_main_context_push_thread_default(context);
    g_autoptr(GCancellable) given_up = g_cancellable_new();
    g_subprocess_wait_check_async(
        run, given_up,
        [](GObject* source, GAsyncResult* result, gpointer data) {
            auto* wait = static_cast<Wait*>(data);
            wait->well = g_subprocess_wait_check_finish(G_SUBPROCESS(source), result, nullptr);
            wait->ended = true;
        },
        &wait);
    GSource* late = g_timeout_source_new(static_cast<guint>(ms));
    g_source_set_callback(
        late,
        [](gpointer cancellable) -> gboolean {
            g_cancellable_cancel(G_CANCELLABLE(cancellable));
            return G_SOURCE_REMOVE;
        },
        given_up, nullptr);
    g_source_attach(late, context);
    while (!wait.ended) {
        g_main_context_iteration(context, TRUE);
    }
    g_source_destroy(late);
    g_source_unref(late);
    if (g_cancellable_is_cancelled(given_up)) {
        g_subprocess_force_exit(run);
    }
    g_main_context_pop_thread_default(context);
    g_main_context_unref(context);
    return wait.well;
}

} // namespace

bool path_is_inside(std::string_view path, std::string_view folder) {
    while (folder.size() > 1 && folder.back() == '/') {
        folder.remove_suffix(1);
    }
    if (folder.empty() || path.substr(0, folder.size()) != folder) {
        return false;
    }
    return path.size() == folder.size() || folder == "/" || path[folder.size()] == '/';
}

bool is_own_fuse(const vermilion::MountEntry& entry, uid_t uid) {
    const bool fuse =
        entry.fstype == "fuse" || entry.fstype == "fuseblk" || entry.fstype.rfind("fuse.", 0) == 0;
    const std::string owner = "user_id=" + std::to_string(uid);
    return fuse && std::find(entry.super_options.begin(), entry.super_options.end(), owner) !=
                       entry.super_options.end();
}

std::vector<vermilion::MountEntry> mounts_inside(const std::vector<vermilion::MountEntry>& table,
                                                 const std::vector<std::string>& drive_points,
                                                 dev_t device) {
    std::vector<vermilion::MountEntry> found;
    for (auto entry = table.rbegin(); entry != table.rend(); ++entry) {
        const bool at_drive = std::find(drive_points.begin(), drive_points.end(),
                                        entry->mount_point) != drive_points.end();
        const bool of_drive = makedev(entry->dev_major, entry->dev_minor) == device;
        if (inside_any(entry->mount_point, drive_points, false) || (of_drive && !at_drive)) {
            found.push_back(*entry); // later mounts first: the one on top comes first
        }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const vermilion::MountEntry& a, const vermilion::MountEntry& b) {
                         return depth(a.mount_point) > depth(b.mount_point);
                     });
    return found;
}

UdisksResult<std::vector<InnerMount>>
find_inner_mounts(const UdisksClient& udisks, const std::vector<vermilion::MountEntry>& table,
                  const std::vector<std::string>& drive_points, dev_t device, uid_t uid) {
    std::vector<InnerMount> inner;
    for (const vermilion::MountEntry& entry : mounts_inside(table, drive_points, device)) {
        const UdisksResult<std::optional<std::string>> system =
            udisks.filesystem_mounted_at(entry.mount_point);
        if (!system) {
            return system.error();
        }
        InnerMount mount{InnerKind::Foreign, entry.mount_point, "",
                         makedev(entry.dev_major, entry.dev_minor)};
        if (system.value()) {
            mount.kind = InnerKind::Udisks;
            mount.object = *system.value();
        } else if (is_own_fuse(entry, uid)) {
            mount.kind = InnerKind::Fuse;
        }
        inner.push_back(mount);
    }
    const UdisksResult<std::vector<UdisksLoop>> loops = udisks.loops_of_user(uid);
    if (!loops) {
        return loops.error();
    }
    for (const UdisksLoop& loop : loops.value()) {
        if (!inside_any(loop.backing_file, drive_points, true)) {
            continue;
        }
        const UdisksResult<std::optional<std::string>> clear = udisks.cleartext_of(loop.object);
        const std::string system = clear && clear.value() ? *clear.value() : loop.object;
        const UdisksResult<std::vector<std::string>> points = udisks.mount_points(system);
        const UdisksResult<dev_t> number = udisks.device_number(system);
        const bool mounted = points && !points.value().empty();
        inner.push_back({InnerKind::Loop, mounted ? points.value().front() : "", loop.object,
                         number ? number.value() : 0});
    }
    return inner;
}

std::vector<InnerMount> undo_inner_mounts(const UdisksClient& udisks,
                                          const FuseUnmount& fuse_unmount,
                                          const std::vector<InnerMount>& inner) {
    std::vector<InnerMount> left;
    for (const InnerMount& mount : inner) {
        bool undone = false;
        switch (mount.kind) {
        case InnerKind::Udisks:
            undone = unmount_any_way(udisks, mount.object);
            break;
        case InnerKind::Fuse:
            undone =
                fuse_unmount(mount.mount_point, false) || fuse_unmount(mount.mount_point, true);
            break;
        case InnerKind::Loop:
            undone = undo_loop(udisks, mount.object);
            break;
        case InnerKind::Foreign:
            break;
        }
        if (!undone) {
            left.push_back(mount);
        }
    }
    return left;
}

bool run_fusermount(const std::string& mount_point, bool lazy) {
    for (const char* name : {"fusermount3", "fusermount"}) {
        // Where the system has it first: a folder of PATH may be on a server that is gone.
        const std::string fixed = std::string("/usr/bin/") + name;
        g_autofree char* program = g_file_test(fixed.c_str(), G_FILE_TEST_IS_EXECUTABLE)
                                       ? g_strdup(fixed.c_str())
                                       : g_find_program_in_path(name);
        if (program == nullptr) {
            continue;
        }
        const char* argv[] = {program, lazy ? "-uz" : "-u", mount_point.c_str(), nullptr};
        g_autoptr(GSubprocess) run =
            g_subprocess_newv(argv,
                              static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                                                            G_SUBPROCESS_FLAGS_STDERR_SILENCE),
                              nullptr);
        return run != nullptr && ends_well(run, kFusermountMs);
    }
    return false;
}

} // namespace madder
