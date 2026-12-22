// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The thumbnail folders walked without following a link, and each thumbnail's Thumb::URI read
// from its first bytes.

#include "apps/vermilion-guard/thumbnail_clean.h"

#include <dirent.h>
#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <optional>

#include "apps/vermilion-guard/png_text.h"
#include "apps/vermilion-guard/trace_prefixes.h"

namespace vermilion {
namespace {

using Folder = std::unique_ptr<DIR, int (*)(DIR*)>;

// The folder `name` of the folder open as `above` (AT_FDCWD: a path), open for reading its names;
// with `follow` false, never through a link. Null when it cannot be opened as a folder.
Folder open_folder(int above, const char* name, bool follow) {
    const int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | (follow ? 0 : O_NOFOLLOW);
    const int fd = ::openat(above, name, flags);
    DIR* dir = fd >= 0 ? ::fdopendir(fd) : nullptr;
    if (fd >= 0 && dir == nullptr) {
        ::close(fd);
    }
    return Folder(dir, &::closedir);
}

// Whether `st` is a regular file small enough to be a thumbnail.
bool may_be_thumbnail(const struct stat& st) {
    return S_ISREG(st.st_mode) && st.st_size <= kLargestThumbnail;
}

// The bytes of the file `name` of the folder open as `folder`; none when it is not a regular file
// of at most kLargestThumbnail bytes or cannot be read.
std::optional<std::string> start_of(int folder, const char* name) {
    struct stat st {};
    if (::fstatat(folder, name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !may_be_thumbnail(st)) {
        return std::nullopt;
    }
    const int fd = ::openat(folder, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return std::nullopt;
    }
    std::size_t got = 0;
    // Asked of the open file too: the name may have changed between the look and the open.
    bool readable = ::fstat(fd, &st) == 0 && may_be_thumbnail(st);
    std::string bytes(readable ? static_cast<std::size_t>(st.st_size) : 0, '\0');
    while (readable && got < bytes.size()) {
        const ssize_t n = ::read(fd, bytes.data() + got, bytes.size() - got);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        readable = n >= 0;
        if (n <= 0) {
            break;
        }
        got += static_cast<std::size_t>(n);
    }
    ::close(fd);
    if (!readable) {
        return std::nullopt;
    }
    bytes.resize(got);
    return bytes;
}

// Whether the PNG that `bytes` begins is a thumbnail of a file under one of `prefixes`.
bool shows_the_drive(const std::string& bytes, const std::vector<std::string>& prefixes,
                     const std::string& home) {
    for (const PngText& text : png_text(bytes)) {
        if (text.keyword == "Thumb::URI" && uri_is_under_any(text.text, prefixes, home)) {
            return true;
        }
    }
    return false;
}

// Deletes the thumbnails of the drive in the open folder `dir`; how many.
int clean_folder(DIR* dir, const std::vector<std::string>& prefixes, const std::string& home) {
    int deleted = 0;
    const int fd = ::dirfd(dir);
    // Every name: a writer that died between saving and renaming leaves its whole thumbnail under
    // a name of its own (GNOME's <md5>.png.XXXXXX, GIO's and Qt's temporary files).
    while (const dirent* entry = ::readdir(dir)) {
        const std::optional<std::string> bytes = start_of(fd, entry->d_name);
        if (bytes && shows_the_drive(*bytes, prefixes, home) &&
            ::unlinkat(fd, entry->d_name, 0) == 0) {
            ++deleted;
        }
    }
    return deleted;
}

} // namespace

int clean_app_thumbnails(const std::string& home_dir,
                         const std::vector<std::string>& uri_prefixes) {
    if (home_dir.empty()) {
        return 0;
    }
    const Folder home = open_folder(AT_FDCWD, home_dir.c_str(), true);
    const Folder var =
        home ? open_folder(::dirfd(home.get()), ".var", false) : Folder(nullptr, &::closedir);
    const Folder apps =
        var ? open_folder(::dirfd(var.get()), "app", false) : Folder(nullptr, &::closedir);
    if (!apps) {
        return 0;
    }
    int deleted = 0;
    while (const dirent* entry = ::readdir(apps.get())) {
        const Folder app = entry->d_name[0] == '.'
                               ? Folder(nullptr, &::closedir)
                               : open_folder(::dirfd(apps.get()), entry->d_name, false);
        const Folder cache =
            app ? open_folder(::dirfd(app.get()), "cache", false) : Folder(nullptr, &::closedir);
        if (cache) {
            deleted += clean_thumbnails(home_dir + "/.var/app/" + entry->d_name + "/cache",
                                        uri_prefixes, home_dir);
        }
    }
    return deleted;
}

int clean_thumbnails(const std::string& cache_dir, const std::vector<std::string>& uri_prefixes,
                     const std::string& home) {
    const std::string path = cache_dir + "/thumbnails";
    const Folder thumbnails = open_folder(AT_FDCWD, path.c_str(), true);
    if (!thumbnails || uri_prefixes.empty()) {
        return 0;
    }
    const int top = ::dirfd(thumbnails.get());
    int deleted = 0;
    for (const char* name : kThumbnailFolders) {
        if (const Folder folder = open_folder(top, name, false)) {
            deleted += clean_folder(folder.get(), uri_prefixes, home);
        }
    }
    const Folder failed = open_folder(top, kFailedThumbnails, false);
    if (!failed) {
        return deleted;
    }
    const int fail = ::dirfd(failed.get());
    while (const dirent* entry = ::readdir(failed.get())) {
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        if (const Folder folder = open_folder(fail, entry->d_name, false)) {
            deleted += clean_folder(folder.get(), uri_prefixes, home);
        }
    }
    return deleted;
}

} // namespace vermilion
