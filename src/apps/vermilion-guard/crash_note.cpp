// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The crash note: its name from the time, its text from the record and the name map, and its
// writing into the project's .vermilion/crash folder without following a link.

#include "apps/vermilion-guard/crash_note.h"

#include <dirent.h>
#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <optional>

#include "project/folder_write.h"
#include "project/project_folder.h"

namespace vermilion {
namespace {

// An open descriptor, closed when the object goes; -1 when the open failed.
struct Fd {
    explicit Fd(int value) : fd(value) {}
    ~Fd() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    const int fd;
};

int open_folder(int above, const char* name) {
    return ::openat(above, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

std::string hex(std::uint64_t value) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%" PRIx64, value);
    return text;
}

const char* signal_name(int signal) {
    switch (signal) {
    case SIGSEGV:
        return "SIGSEGV";
    case SIGBUS:
        return "SIGBUS";
    case SIGILL:
        return "SIGILL";
    case SIGFPE:
        return "SIGFPE";
    case SIGABRT:
        return "SIGABRT";
    default:
        return "signal";
    }
}

std::string local_time(std::int64_t us, const char* format) {
    g_autoptr(GDateTime) time = g_date_time_new_from_unix_local(us / G_USEC_PER_SEC);
    g_autofree char* text = time != nullptr ? g_date_time_format(time, format) : nullptr;
    return text != nullptr ? text : "unknown";
}

std::string duration(std::int64_t started_us, std::int64_t ended_us) {
    if (started_us <= 0 || ended_us <= started_us) {
        return "unknown";
    }
    const std::int64_t seconds = (ended_us - started_us) / G_USEC_PER_SEC;
    char text[64];
    std::snprintf(text, sizeof text, "%" PRId64 " h %" PRId64 " min %" PRId64 " s", seconds / 3600,
                  seconds / 60 % 60, seconds % 60);
    return text;
}

// One frame's line, without its number. A return address points after its call, so the address
// less 1 is placed and named (step 1's notes), and the offsets shown are the return address's.
std::string frame_text(const CrashNote& note, std::uint64_t address) {
    const std::optional<MapsLocation> place =
        address != 0 ? locate(note.maps, address - 1) : std::nullopt;
    if (!place) {
        char text[24];
        std::snprintf(text, sizeof text, "0x%016" PRIx64, address);
        return text;
    }
    if (note.names != nullptr && !place->deleted && place->path == note.program) {
        const std::optional<FunctionAt> function = note.names->lookup(place->offset);
        if (function) {
            return function->name + " + " + hex(function->offset + 1);
        }
    }
    return place->path + " + " + hex(place->offset + 1);
}

// Deletes the oldest notes of the folder `crash` beyond the kCrashNotesKept newest.
// Keeps `written` and the kCrashNotesKept - 1 newest other notes by name; the rest go.
void keep_newest(int crash, const std::string& written) {
    const int listed = ::dup(crash);
    DIR* dir = listed >= 0 ? ::fdopendir(listed) : nullptr;
    if (dir == nullptr) {
        if (listed >= 0) {
            ::close(listed);
        }
        return;
    }
    std::vector<std::string> notes;
    while (const dirent* entry = ::readdir(dir)) {
        if (is_crash_note_name(entry->d_name) && written != entry->d_name) {
            notes.emplace_back(entry->d_name);
        }
    }
    ::closedir(dir);
    std::sort(notes.begin(), notes.end());
    const std::size_t others = kCrashNotesKept - 1; // the note just written is never deleted
    const std::size_t extra = notes.size() > others ? notes.size() - others : 0;
    for (std::size_t i = 0; i < extra; ++i) {
        ::unlinkat(crash, notes[i].c_str(), 0); // a link goes, its target stays
    }
}

} // namespace

std::string crash_note_name(std::int64_t ended_us) {
    return local_time(ended_us, "%Y-%m-%d_%H-%M-%S") + ".txt";
}

bool is_crash_note_name(std::string_view name) {
    constexpr std::string_view form = "0000-00-00_00-00-00.txt";
    if (name.size() != form.size()) {
        return false;
    }
    for (std::size_t i = 0; i < form.size(); ++i) {
        if (form[i] == '0' ? !g_ascii_isdigit(name[i]) : name[i] != form[i]) {
            return false;
        }
    }
    return true;
}

std::string crash_note_text(const CrashNote& note) {
    std::string text = "Vermilion Editor crashed.\n";
    text += "Version: " + note.version + "\n";
    text += "Time: " + local_time(note.ended_us, "%Y-%m-%d %H:%M:%S %:z") + "\n";
    text += "Ran for: " + duration(note.started_us, note.ended_us) + "\n";
    text += std::string("Signal: ") + signal_name(note.record.signal) + " (" +
            std::to_string(note.record.signal) + ")\n";
    text += "Call stack, innermost first:\n";
    const std::uint32_t count = std::min<std::uint32_t>(note.record.frame_count, kCrashFrames);
    for (std::uint32_t i = 0; i < count; ++i) {
        text += "#" + std::to_string(i) + " " + frame_text(note, note.record.frames[i]) + "\n";
    }
    return text;
}

Status write_crash_note(const std::string& mount_point, const std::string& name,
                        const std::string& text, dev_t device) {
    const std::string folder = mount_point + "/" + kProjectFolderName + "/" + kCrashFolder;
    const std::string path = folder + "/" + name;
    const Fd mount(open_folder(AT_FDCWD, mount_point.c_str()));
    const Fd vermilion(mount.fd >= 0 ? open_folder(mount.fd, kProjectFolderName) : -1);
    struct stat on_mount {};
    struct stat on_project {};
    if (device != 0 && vermilion.fd >= 0 &&
        (::fstat(mount.fd, &on_mount) != 0 || ::fstat(vermilion.fd, &on_project) != 0 ||
         on_mount.st_dev != device || on_project.st_dev != device)) {
        return Status::err(folder_write_error(path, kCrashNoteNotOnDriveReason));
    }
    if (vermilion.fd >= 0 && ::mkdirat(vermilion.fd, kCrashFolder, 0700) != 0 && errno != EEXIST) {
        return Status::err(folder_write_error(path, g_strerror(errno)));
    }
    const Fd crash(vermilion.fd >= 0 ? open_folder(vermilion.fd, kCrashFolder) : -1);
    if (crash.fd < 0) {
        const int error = errno;
        const bool in_way = error == ELOOP || error == ENOTDIR;
        return Status::err(
            folder_write_error(path, in_way ? kCrashNoteLinkReason : g_strerror(error)));
    }
    const Status written = write_folder_file(crash.fd, name, path, text, FolderWrite::Personal);
    if (written) {
        keep_newest(crash.fd, name);
    }
    return written;
}

} // namespace vermilion
