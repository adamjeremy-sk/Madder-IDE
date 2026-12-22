// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The recently used files list read whole, its items under the drive removed through GLib, and
// the list written back only when one was.

#include "apps/vermilion-guard/recent_clean.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <memory>
#include <mutex>
#include <utility>

#include "apps/vermilion-guard/trace_prefixes.h"
#include "project/folder_write.h"

namespace vermilion {
namespace {

// A descriptor, closed when it goes; -1 when the open failed.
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

// Whether `st` is a list that may be read.
bool may_read(const struct stat& st) {
    return S_ISREG(st.st_mode) && st.st_size <= kLargestRecentFiles;
}

// Whether a failure with `error` (an errno) means there is no list to clean.
bool nothing_there(int error) {
    return error == ENOENT || error == ENOTDIR || error == ELOOP;
}

using Bookmarks = std::unique_ptr<GBookmarkFile, decltype(&g_bookmark_file_free)>;

// The list in the folder `folder`, whose name for a message is `path`; null when there is none to
// clean (missing, a link, not a regular file, empty or too large).
Result<Bookmarks> read_list(int folder, const std::string& path) {
    const auto none = [] { return Result<Bookmarks>::ok({nullptr, &g_bookmark_file_free}); };
    const auto failed = [&path](const std::string& reason) {
        return Result<Bookmarks>::err(Error{"Could not read " + path + ": " + reason});
    };
    struct stat st {};
    if (::fstatat(folder, kRecentFilesName, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        return nothing_there(errno) ? none() : failed(g_strerror(errno));
    }
    if (!may_read(st)) {
        return none();
    }
    const Fd file(
        ::openat(folder, kRecentFilesName, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (file.fd < 0 || ::fstat(file.fd, &st) != 0) {
        return nothing_there(errno) ? none() : failed(g_strerror(errno));
    }
    if (!may_read(st)) {
        return none();
    }
    std::string bytes(static_cast<std::size_t>(st.st_size), '\0');
    std::size_t got = 0;
    while (got < bytes.size()) {
        const ssize_t n = ::read(file.fd, bytes.data() + got, bytes.size() - got);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0) {
            return failed(g_strerror(errno));
        }
        if (n == 0) {
            break;
        }
        got += static_cast<std::size_t>(n);
    }
    bytes.resize(got);
    if (bytes.empty()) {
        return none();
    }
    Bookmarks list(g_bookmark_file_new(), &g_bookmark_file_free);
    if (!g_bookmark_file_load_from_data(list.get(), bytes.data(), bytes.size(), nullptr)) {
        return failed(kRecentFilesUnreadReason);
    }
    return Result<Bookmarks>::ok(std::move(list));
}

// The URIs of `list` that `is_the_drives` picks.
std::vector<std::string> picked(GBookmarkFile* list, const UriTest& is_the_drives) {
    std::vector<std::string> found;
    g_auto(GStrv) uris = g_bookmark_file_get_uris(list, nullptr);
    for (char** uri = uris; uri != nullptr && *uri != nullptr; ++uri) {
        if (is_the_drives(*uri)) {
            found.emplace_back(*uri);
        }
    }
    return found;
}

} // namespace

Result<int> clean_recent_files(const std::string& data_dir, const UriTest& is_the_drives) {
    using Removed = Result<int>;
    const std::string path = data_dir + "/" + kRecentFilesName;
    const Fd folder(::open(data_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder.fd < 0) {
        return nothing_there(errno)
                   ? Removed::ok(0)
                   : Removed::err(Error{"Could not read " + path + ": " + g_strerror(errno)});
    }
    const Result<Bookmarks> seen = read_list(folder.fd, path);
    if (!seen || seen.value() == nullptr) {
        return seen ? Removed::ok(0) : Removed::err(seen.error());
    }
    // Asked before the lock is taken: a link on a mount that does not answer can hold it for good.
    const std::vector<std::string> to_remove = picked(seen.value().get(), is_the_drives);
    if (to_remove.empty()) {
        return Removed::ok(0);
    }
    // One at a time in the guard: each reads the list, removes its drive's items and writes it
    // back, so two at once would put back what the other removed.
    static std::mutex one_at_a_time;
    const std::lock_guard<std::mutex> held(one_at_a_time);
    const Result<Bookmarks> now = read_list(folder.fd, path);
    if (!now || now.value() == nullptr) {
        return now ? Removed::ok(0) : Removed::err(now.error());
    }
    GBookmarkFile* list = now.value().get();
    int removed = 0;
    for (const std::string& uri : to_remove) {
        removed += g_bookmark_file_remove_item(list, uri.c_str(), nullptr) ? 1 : 0;
    }
    if (removed == 0) {
        return Removed::ok(0); // another cleaning, or a program, removed them meanwhile
    }
    gsize length = 0;
    g_autofree char* text = g_bookmark_file_to_data(list, &length, nullptr);
    if (text == nullptr) {
        return Removed::err(folder_write_error(path, "GLib could not write the list"));
    }
    const Status written = write_folder_file(folder.fd, kRecentFilesName, path,
                                             std::string(text, length), FolderWrite::Personal);
    return written ? Removed::ok(removed) : Removed::err(written.error());
}

Result<int> clean_recent_files(const std::string& data_dir,
                               const std::vector<std::string>& uri_prefixes,
                               const std::string& home) {
    return clean_recent_files(data_dir, [&](const std::string& uri) {
        return uri_is_under_any(uri, uri_prefixes, home);
    });
}

} // namespace vermilion
