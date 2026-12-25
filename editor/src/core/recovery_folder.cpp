// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Opens the recovery folder without following a link in its last two parts, and works in it with
// the calls that take an open folder (openat, fstatat, renameat, unlinkat).

#include "core/recovery_folder.h"

#include <dirent.h>
#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <memory>
#include <utility>

#include "core/translate.h"

namespace vermilion {

namespace {

constexpr int kFolderFlags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
constexpr int kTempTries = 100;

Error errno_error(const char* what) {
    return Error{std::string(what) + ": " + g_strerror(errno)};
}

// Owns a file descriptor: closes it when it goes out of scope, unless finish() or release() did
// something else with it.
class Fd {
public:
    explicit Fd(int fd) : fd_(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    int value() const { return fd_; }

    // Gives the descriptor to the caller.
    int release() { return std::exchange(fd_, -1); }

    // Closes now and says whether that worked (a delayed write error shows only there).
    bool finish() { return ::close(release()) == 0; }

private:
    int fd_;
};

// Puts every byte of `bytes` out on `fd`. A short write goes on with the rest.
Status write_all(int fd, std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t n = ::write(fd, bytes.data(), bytes.size());
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0) {
            return Status::err(errno_error("write"));
        }
        if (n == 0) {
            return Status::err(Error{tr("write: no bytes")});
        }
        bytes.remove_prefix(static_cast<std::size_t>(n));
    }
    return ok_status();
}

// Opens `name` in the open folder `above` (AT_FDCWD for a path), never through a link in its last
// part: the descriptor, or -1 with errno set.
int open_folder(int above, const char* name) {
    int fd = -1;
    do {
        fd = ::openat(above, name, kFolderFlags);
    } while (fd < 0 && errno == EINTR);
    return fd;
}

// The error for a folder that did not open. A link gives ELOOP or ENOTDIR, as a file does.
Error folder_error() {
    if (errno == ELOOP || errno == ENOTDIR) {
        return Error{tr(kRecoveryLinkMessage)};
    }
    return errno_error(tr("open folder"));
}

// A name for the temporary file: the prefix and six random letters or digits.
std::string temp_name(std::string_view prefix) {
    static constexpr char kLetters[] =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::string name(prefix);
    for (int i = 0; i < 6; ++i) {
        name.push_back(kLetters[g_random_int_range(0, sizeof kLetters - 1)]);
    }
    return name;
}

} // namespace

Result<std::optional<RecoveryFolder>> RecoveryFolder::open(const std::string& path) {
    using Opened = Result<std::optional<RecoveryFolder>>;
    g_autofree char* above_path = g_path_get_dirname(path.c_str());
    g_autofree char* name = g_path_get_basename(path.c_str());
    const Fd above(open_folder(AT_FDCWD, above_path));
    const int fd = above.value() < 0 ? -1 : open_folder(above.value(), name);
    if (fd < 0) {
        return errno == ENOENT ? Opened::ok(std::nullopt) : Opened::err(folder_error());
    }
    return Opened::ok(RecoveryFolder(fd));
}

Result<RecoveryFolder> RecoveryFolder::make(const std::string& path) {
    using Made = Result<RecoveryFolder>;
    g_autofree char* above_path = g_path_get_dirname(path.c_str());
    g_autofree char* name = g_path_get_basename(path.c_str());
    if (g_mkdir_with_parents(above_path, 0700) != 0) {
        return Made::err(errno_error(tr("make folder")));
    }
    const Fd above(open_folder(AT_FDCWD, above_path));
    if (above.value() < 0) {
        return Made::err(folder_error());
    }
    return make_in(above.value(), {name});
}

Result<RecoveryFolder> RecoveryFolder::make_in(int above,
                                               std::initializer_list<const char*> names) {
    using Made = Result<RecoveryFolder>;
    RecoveryFolder folder(-1);
    for (const char* name : names) {
        const int from = folder.fd_ < 0 ? above : folder.fd_;
        if (::mkdirat(from, name, 0700) != 0 && errno != EEXIST) {
            return Made::err(errno_error(tr("make folder")));
        }
        const int fd = open_folder(from, name);
        if (fd < 0) {
            return Made::err(folder_error());
        }
        folder = RecoveryFolder(fd); // and the one before it closed
    }
    return Made::ok(std::move(folder));
}

RecoveryFolder::~RecoveryFolder() {
    if (fd_ >= 0) {
        ::close(fd_);
    }
}

RecoveryFolder::RecoveryFolder(RecoveryFolder&& other) noexcept
    : fd_(std::exchange(other.fd_, -1)) {}

RecoveryFolder& RecoveryFolder::operator=(RecoveryFolder&& other) noexcept {
    std::swap(fd_, other.fd_);
    return *this;
}

// The folder is opened a second time for the reading, since closedir() closes what it was given.
Result<std::vector<RecoveryEntry>> RecoveryFolder::entries() const {
    using Entries = Result<std::vector<RecoveryEntry>>;
    Fd again(open_folder(fd_, "."));
    if (again.value() < 0) {
        return Entries::err(errno_error(tr("open folder")));
    }
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(::fdopendir(again.value()), &::closedir);
    if (dir == nullptr) {
        return Entries::err(errno_error(tr("read folder")));
    }
    again.release(); // closedir() closes it
    std::vector<RecoveryEntry> entries;
    while (true) {
        errno = 0;
        const struct dirent* found = ::readdir(dir.get());
        if (found == nullptr) {
            break;
        }
        const std::string name = found->d_name;
        struct stat info;
        if (name == "." || name == ".." ||
            ::fstatat(fd_, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
            continue;
        }
        entries.push_back(RecoveryEntry{name, S_ISREG(info.st_mode), S_ISDIR(info.st_mode)});
    }
    if (errno != 0) {
        return Entries::err(errno_error(tr("read folder")));
    }
    return Entries::ok(std::move(entries));
}

Result<RecoveryPrefix> RecoveryFolder::read(const std::string& name, std::uint64_t max_bytes,
                                            std::uint64_t max_size) const {
    using Read = Result<RecoveryPrefix>;
    const Fd file(::openat(fd_, name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (file.value() < 0) {
        return Read::err(errno_error("open"));
    }
    struct stat info;
    if (::fstat(file.value(), &info) != 0) {
        return Read::err(errno_error("fstat"));
    }
    if (!S_ISREG(info.st_mode)) {
        return Read::err(Error{tr("not a regular file")});
    }
    RecoveryPrefix prefix;
    prefix.size = static_cast<std::uint64_t>(info.st_size);
    if (prefix.size > max_size) {
        return Read::err(Error{tr("too large")});
    }
    prefix.bytes.resize(prefix.size < max_bytes ? prefix.size : max_bytes);
    std::size_t done = 0;
    while (done < prefix.bytes.size()) {
        const ssize_t n =
            ::read(file.value(), prefix.bytes.data() + done, prefix.bytes.size() - done);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0) {
            return Read::err(errno_error("read"));
        }
        if (n == 0) {
            return Read::err(Error{tr("changed while it was read")});
        }
        done += static_cast<std::size_t>(n);
    }
    return Read::ok(std::move(prefix));
}

Status RecoveryFolder::write(const std::string& name, std::string_view temp_prefix,
                             std::string_view head, std::string_view text) const {
    std::string temp;
    int made = -1;
    for (int i = 0; i < kTempTries && made < 0; ++i) {
        temp = temp_name(temp_prefix);
        made =
            ::openat(fd_, temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (made < 0 && errno != EEXIST && errno != EINTR) {
            break;
        }
    }
    if (made < 0) {
        return Status::err(errno_error(tr("make file")));
    }
    Fd file(made);
    Status status = write_all(file.value(), head);
    if (status.is_ok()) {
        status = write_all(file.value(), text);
    }
    if (status.is_ok() && ::fsync(file.value()) != 0) {
        status = Status::err(errno_error("fsync"));
    }
    if (status.is_ok() && !file.finish()) {
        status = Status::err(errno_error("close"));
    }
    if (status.is_ok() && ::renameat(fd_, temp.c_str(), fd_, name.c_str()) != 0) {
        status = Status::err(errno_error("rename"));
    }
    if (!status.is_ok()) {
        ::unlinkat(fd_, temp.c_str(), 0);
    }
    return status;
}

Status RecoveryFolder::remove(const std::string& name) const {
    if (::unlinkat(fd_, name.c_str(), 0) == 0 || errno == ENOENT) {
        return ok_status();
    }
    return Status::err(errno_error("unlink"));
}

} // namespace vermilion
