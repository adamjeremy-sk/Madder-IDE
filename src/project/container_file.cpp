// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The container file made, opened and grown through descriptors, filled from getrandom(), with the
// file system and the free space looked at first (container_file_system.cpp).

#include "project/container_file.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#include "core/hash_key.h"
#include "project/container_name.h"
#include "project/folder_read.h"
#include "project/luks_header.h"

namespace madder {

namespace {

// The largest size: a file's offsets are signed 64-bit numbers.
constexpr std::uint64_t kMostBytes = 0x7fffffffffffffffULL;

Error file_error(const char* verb, const std::string& path, const std::string& reason) {
    return Error{std::string("Could not ") + verb + " " + path + ": " + reason};
}

bool size_allowed(std::uint64_t size, std::uint64_t least) {
    return size >= least && size <= kMostBytes && size % kContainerBlockBytes == 0;
}

// A folder opened by its real path, links followed; closed when the object goes.
struct OpenFolder {
    explicit OpenFolder(const std::string& folder) {
        std::unique_ptr<char, decltype(&std::free)> found(::realpath(folder.c_str(), nullptr),
                                                          &std::free);
        fd = found == nullptr ? -1 : ::open(found.get(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        reason = fd < 0 ? g_strerror(errno) : "";
        real = fd < 0 ? "" : found.get();
    }
    ~OpenFolder() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    OpenFolder(const OpenFolder&) = delete;
    OpenFolder& operator=(const OpenFolder&) = delete;

    int fd = -1;
    std::string real;
    std::string reason; // the system's, when fd is -1
};

// Empty when the open file `fd` may be used as a container (see ContainerFile::open), with its
// fstat() in `st`; else the REASON.
std::string use_fault(int fd, FileSystemCall file_system, std::uint64_t least, struct stat& st) {
    std::string reason = file_system_fault(fd, file_system, 0, 0);
    if (!reason.empty()) {
        return reason;
    }
    if (::fstat(fd, &st) != 0) {
        return g_strerror(errno);
    }
    if (!S_ISREG(st.st_mode)) {
        return kNotPlainFileReason;
    }
    if (st.st_uid != ::getuid()) {
        return kOtherOwnerReason;
    }
    if (!size_allowed(static_cast<std::uint64_t>(st.st_size), least)) {
        return luks_not_ours_reason("a size Madder does not make");
    }
    return {};
}

// Writes all `size` bytes of `data` at `offset`; false with errno set when a write fails.
bool write_at(int fd, const unsigned char* data, std::size_t size, std::uint64_t offset) {
    while (size > 0) {
        const ssize_t n = ::pwrite(fd, data, size, static_cast<off_t>(offset));
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            errno = n == 0 ? EIO : errno;
            return false;
        }
        data += n;
        size -= static_cast<std::size_t>(n);
        offset += static_cast<std::uint64_t>(n);
    }
    return true;
}

// Fills the bytes `from` to `to` of `fd` with random bytes (see ContainerFile::make) and flushes
// the file to the disk. Empty when done, else the REASON.
std::string fill(int fd, std::uint64_t from, std::uint64_t to, const ContainerProgress& progress,
                 const std::atomic<bool>* cancel) {
    std::vector<unsigned char> block(kContainerFillBytes);
    const vermilion::KeySource from_kernel = vermilion::system_key_sources().kernel; // getrandom()
    const std::uint64_t total = to - from;
    std::uint64_t done = 0;
    std::uint64_t told = 0;
    while (done < total) {
        if (cancel != nullptr && cancel->load()) {
            return kContainerCancelledReason;
        }
        const auto size = static_cast<std::size_t>(std::min(kContainerFillBytes, total - done));
        if (!from_kernel(block.data(), size)) {
            return kNoRandomReason;
        }
        if (!write_at(fd, block.data(), size, from + done)) {
            return g_strerror(errno);
        }
        done += size;
        if (progress && (done - told >= kContainerReportBytes || done == total)) {
            progress(done, total);
            told = done;
        }
    }
    return ::fsync(fd) == 0 ? std::string() : g_strerror(errno);
}

// Removes `name` from `folder` if it is still the file open as `fd`.
void remove_made(int folder, const std::string& name, int fd) {
    struct stat open_file {};
    struct stat named {};
    if (::fstat(fd, &open_file) == 0 &&
        ::fstatat(folder, name.c_str(), &named, AT_SYMLINK_NOFOLLOW) == 0 &&
        open_file.st_dev == named.st_dev && open_file.st_ino == named.st_ino) {
        ::unlinkat(folder, name.c_str(), 0);
    }
}

} // namespace

ContainerFile::ContainerFile(int fd, int folder, std::string path, std::uint64_t size)
    : fd_(fd), folder_(folder), path_(std::move(path)), size_(size) {}

ContainerFile::ContainerFile(ContainerFile&& other) noexcept
    : fd_(std::exchange(other.fd_, -1)), folder_(std::exchange(other.folder_, -1)),
      path_(std::move(other.path_)), size_(other.size_) {}

ContainerFile& ContainerFile::operator=(ContainerFile&& other) noexcept {
    if (this != &other) {
        for (const int open : {fd_, folder_}) {
            if (open >= 0) {
                ::close(open);
            }
        }
        fd_ = std::exchange(other.fd_, -1);
        folder_ = std::exchange(other.folder_, -1);
        path_ = std::move(other.path_);
        size_ = other.size_;
    }
    return *this;
}

ContainerFile::~ContainerFile() {
    for (const int open : {fd_, folder_}) {
        if (open >= 0) {
            ::close(open);
        }
    }
}

Result<std::optional<ContainerFile>>
ContainerFile::make(const std::string& folder, const std::string& name, std::uint64_t size,
                    const ContainerProgress& progress, const std::atomic<bool>* cancel,
                    FileSystemCall file_system, std::uint64_t least) {
    using Made = Result<std::optional<ContainerFile>>;
    const std::string path = folder + "/" + name;
    if (!is_container_file_name(name)) {
        return Made::err(file_error("make", path, kNotContainerNameReason));
    }
    if (!size_allowed(size, least)) {
        return Made::err(file_error("make", path, kContainerSizeReason));
    }
    const OpenFolder dir(folder);
    if (dir.fd < 0) {
        return Made::err(file_error("make", path, dir.reason));
    }
    remove_leftover_parts(dir.fd);
    std::string reason = file_system_fault(dir.fd, file_system, size, size);
    if (!reason.empty()) {
        return Made::err(file_error("make", path, reason));
    }
    struct stat taken {};
    if (::fstatat(dir.fd, name.c_str(), &taken, AT_SYMLINK_NOFOLLOW) == 0) {
        return Made::ok(std::nullopt);
    }
    const std::string part = container_part_name(name);
    const int fd =
        ::openat(dir.fd, part.c_str(), O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return errno == EEXIST ? Made::ok(std::nullopt)
                               : Made::err(file_error("make", path, g_strerror(errno)));
    }
    ContainerFile file(fd, ::fcntl(dir.fd, F_DUPFD_CLOEXEC, 0), dir.real + "/" + part, size);
    reason = write_in_place(fd, file_system);
    if (reason.empty()) {
        reason = fill(fd, 0, size, progress, cancel);
    }
    if (!reason.empty()) {
        remove_made(dir.fd, part, fd);
        return Made::err(file_error("make", path, reason));
    }
    ::fsync(dir.fd);
    return Made::ok(std::move(file));
}

Result<ContainerFile> ContainerFile::open(const std::string& path, FileSystemCall file_system,
                                          std::uint64_t least) {
    const std::filesystem::path where(path);
    const std::string name = where.filename().string();
    if (!g_str_has_suffix(name.c_str(), kContainerSuffix.data())) {
        return Result<ContainerFile>::err(file_error("open", path, kNotPvpReason));
    }
    const OpenFolder dir(where.has_parent_path() ? where.parent_path().string() : ".");
    if (dir.fd < 0) {
        return Result<ContainerFile>::err(file_error("open", path, dir.reason));
    }
    const int fd = ::openat(dir.fd, name.c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        const std::string reason = errno == ELOOP ? kLinkReason : g_strerror(errno);
        return Result<ContainerFile>::err(file_error("open", path, reason));
    }
    ContainerFile file(fd, ::fcntl(dir.fd, F_DUPFD_CLOEXEC, 0), dir.real + "/" + name, 0);
    struct stat st {};
    const std::string reason = use_fault(fd, file_system, least, st);
    if (!reason.empty()) {
        return Result<ContainerFile>::err(file_error("open", path, reason));
    }
    file.size_ = static_cast<std::uint64_t>(st.st_size);
    return Result<ContainerFile>::ok(std::move(file));
}

Status ContainerFile::grow(std::uint64_t size, const ContainerProgress& progress,
                           const std::atomic<bool>* cancel, FileSystemCall file_system,
                           std::uint64_t least) {
    std::string reason = !size_allowed(size, least) ? kContainerSizeReason
                         : size <= size_            ? kNotLargerReason
                                         : file_system_fault(fd_, file_system, size - size_, size);
    if (!reason.empty()) {
        return Status::err(file_error("grow", path_, reason));
    }
    reason = fill(fd_, size_, size, progress, cancel);
    if (!reason.empty()) {
        const int cut = ::ftruncate(fd_, static_cast<off_t>(size_)); // the first failure is told
        static_cast<void>(cut);
        return Status::err(file_error("grow", path_, reason));
    }
    size_ = size;
    return ok_status();
}

} // namespace madder
