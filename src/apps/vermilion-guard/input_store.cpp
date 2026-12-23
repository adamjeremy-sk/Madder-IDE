// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The store of each session's last input in the runtime folder: its text, read and written
// without following a link.

#include "apps/vermilion-guard/input_store.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>

#include "project/folder_write.h"
#include "project/guard_protocol.h"

namespace vermilion {

namespace {

// The store's folder in `runtime_dir`, opened without following a link; made first when `make`.
GuardFd open_store_folder(const std::string& runtime_dir, bool make) {
    const GuardFd runtime(::open(runtime_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (runtime.get() < 0) {
        return GuardFd();
    }
    if (make && ::mkdirat(runtime.get(), kInputStoreFolder, 0700) != 0 && errno != EEXIST) {
        return GuardFd();
    }
    return GuardFd(::openat(runtime.get(), kInputStoreFolder,
                            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
}

} // namespace

bool is_input_store_session(std::string_view id) {
    if (id.empty() || id.size() > 32) {
        return false;
    }
    for (const char c : id) {
        if (!g_ascii_isalnum(c)) {
            return false;
        }
    }
    return true;
}

std::string input_store_text(const LastInputs& inputs) {
    std::string text;
    std::size_t kept = 0;
    for (const auto& [id, time] : inputs) {
        if (kept < kInputStoreSessions && is_input_store_session(id)) {
            text += id + " " + std::to_string(time) + "\n";
            ++kept;
        }
    }
    return text;
}

LastInputs parse_input_store(std::string_view text) {
    LastInputs inputs;
    while (!text.empty() && inputs.size() < kInputStoreSessions) {
        const std::size_t end = text.find('\n');
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        const std::size_t space = line.find(' ');
        if (space == std::string_view::npos || !is_input_store_session(line.substr(0, space))) {
            continue;
        }
        const std::string_view number = line.substr(space + 1);
        std::int64_t time = 0;
        const auto [past, error] =
            std::from_chars(number.data(), number.data() + number.size(), time);
        if (error == std::errc() && past == number.data() + number.size() && time > 0) {
            inputs[std::string(line.substr(0, space))] = time;
        }
    }
    return inputs;
}

LastInputs read_input_store(const std::string& runtime_dir) {
    const GuardFd folder = open_store_folder(runtime_dir, false);
    const GuardFd file(folder.get() < 0 ? -1
                                        : ::openat(folder.get(), kInputStoreName,
                                                   O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat info {};
    if (file.get() < 0 || ::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode) ||
        static_cast<std::size_t>(info.st_size) > kInputStoreLimit) {
        return {};
    }
    std::string text(static_cast<std::size_t>(info.st_size), '\0');
    const ssize_t got = ::read(file.get(), text.data(), text.size());
    text.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return parse_input_store(text);
}

Status write_input_store(const std::string& runtime_dir, const LastInputs& inputs) {
    const std::string folder_path = runtime_dir + "/" + kInputStoreFolder;
    const GuardFd folder = open_store_folder(runtime_dir, true);
    if (folder.get() < 0) {
        return Status::err(folder_write_error(folder_path, g_strerror(errno)));
    }
    return write_folder_file(folder.get(), kInputStoreName, folder_path + "/" + kInputStoreName,
                             input_store_text(inputs), FolderWrite::Personal);
}

} // namespace vermilion
