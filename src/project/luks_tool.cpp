// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// cryptsetup found and run through GSubprocess, its keys fed through pipes, its answer read.

#include "project/luks_tool.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <sys/resource.h>
#include <unistd.h>

#include <cerrno>
#include <climits>

namespace vermilion {

namespace {

constexpr std::size_t kMostReasonCharacters = 200;

LuksRun failed(std::string reason) {
    return LuksRun{LuksOutcome::Failed, std::move(reason)};
}

// Writes all of `key` into the empty pipe `fd`, again when a signal stops the write.
bool write_key(int fd, std::string_view key) {
    std::size_t done = 0;
    while (done < key.size()) {
        const ssize_t wrote = ::write(fd, key.data() + done, key.size() - done);
        if (wrote < 0 && errno == EINTR) {
            continue;
        }
        if (wrote <= 0) {
            return false;
        }
        done += static_cast<std::size_t>(wrote);
    }
    return true;
}

// The last line of `output` that holds anything, every byte that is not printable ASCII made a
// '?', at most kMostReasonCharacters of it; empty when there is none.
std::string last_line(GBytes* output) {
    gsize size = 0;
    const char* data =
        output != nullptr ? static_cast<const char*>(g_bytes_get_data(output, &size)) : nullptr;
    std::string_view text(data != nullptr ? data : "", size);
    while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) {
        text.remove_suffix(1);
    }
    const std::size_t newline = text.rfind('\n');
    std::string line(text.substr(newline == std::string_view::npos ? 0 : newline + 1)
                         .substr(0, kMostReasonCharacters));
    for (char& c : line) {
        if (c < 0x20 || c > 0x7e) {
            c = '?';
        }
    }
    return line;
}

// Runs in the child between fork and exec: cryptsetup gets no core dump, since it holds the keys
// and the volume key, and PR_SET_DUMPABLE does not survive exec. A limit of exactly 1 byte, soft
// and hard, makes the kernel write no core file (it needs a page at least) and call no core
// handler (apport), which it refuses to do at that limit. Only setrlimit(), which is safe there.
void no_core_dump(gpointer) {
    const struct rlimit one = {1, 1};
    ::setrlimit(RLIMIT_CORE, &one);
}

} // namespace

Result<LuksTool> LuksTool::find(const std::vector<std::string>& places) {
    for (const std::string& place : places) {
        if (g_file_test(place.c_str(), G_FILE_TEST_IS_EXECUTABLE) &&
            !g_file_test(place.c_str(), G_FILE_TEST_IS_DIR)) {
            return Result<LuksTool>::ok(LuksTool(place));
        }
    }
    return Result<LuksTool>::err(Error{kNoCryptsetupReason});
}

LuksRun LuksTool::format(int container_fd, const std::string& uuid, std::string_view password,
                         const ContainerCost& cost) const {
    return run(luks_format_arguments(uuid, cost), container_fd, {password});
}

LuksRun LuksTool::add_key(int container_fd, int slot, std::string_view key,
                          std::string_view new_key, const ContainerCost& cost) const {
    return run(luks_add_key_arguments(slot, cost), container_fd, {key, new_key});
}

LuksRun LuksTool::change_password(int container_fd, std::string_view old_password,
                                  std::string_view new_password, const ContainerCost& cost) const {
    return run(luks_change_password_arguments(cost), container_fd, {old_password, new_password});
}

LuksRun LuksTool::kill_password(int container_fd, std::string_view recovery_key) const {
    return run(luks_kill_password_arguments(), container_fd, {recovery_key});
}

LuksRun LuksTool::run(const std::vector<std::string>& arguments, int container_fd,
                      std::initializer_list<std::string_view> keys) const {
    // The launcher owns every descriptor it is given and closes them when it goes.
    g_autoptr(GSubprocessLauncher) launcher =
        g_subprocess_launcher_new(static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                                                                G_SUBPROCESS_FLAGS_STDERR_PIPE));
    g_subprocess_launcher_setenv(launcher, "LC_ALL", "C", TRUE);
    g_subprocess_launcher_set_child_setup(launcher, no_core_dump, nullptr, nullptr);
    const int container = ::fcntl(container_fd, F_DUPFD_CLOEXEC, 0);
    if (container < 0) {
        return failed(std::string("its descriptor could not be passed on: ") + g_strerror(errno));
    }
    g_subprocess_launcher_take_fd(launcher, container, kLuksContainerFd);
    int target = kLuksKeyFd;
    for (const std::string_view key : keys) {
        int ends[2] = {-1, -1};
        if (key.size() > PIPE_BUF || !g_unix_open_pipe(ends, FD_CLOEXEC, nullptr)) {
            return failed("a key could not be passed to cryptsetup");
        }
        const bool written = write_key(ends[1], key);
        ::close(ends[1]);
        g_subprocess_launcher_take_fd(launcher, ends[0], target++);
        if (!written) {
            return failed("a key could not be passed to cryptsetup");
        }
    }
    std::vector<const char*> argv = {program_.c_str()};
    for (const std::string& argument : arguments) {
        argv.push_back(argument.c_str());
    }
    argv.push_back(nullptr);
    g_autoptr(GError) error = nullptr;
    g_autoptr(GSubprocess) process = g_subprocess_launcher_spawnv(launcher, argv.data(), &error);
    if (process == nullptr) {
        return failed(std::string("cryptsetup could not be started: ") + error->message);
    }
    g_autoptr(GBytes) output = nullptr;
    if (!g_subprocess_communicate(process, nullptr, nullptr, nullptr, &output, &error)) {
        g_subprocess_wait(process, nullptr, nullptr);
        return failed(std::string("cryptsetup's answer could not be read: ") + error->message);
    }
    if (!g_subprocess_get_if_exited(process)) {
        return failed("cryptsetup was stopped by a signal");
    }
    const int status = g_subprocess_get_exit_status(process);
    if (status == 0) {
        return LuksRun{LuksOutcome::Done, {}};
    }
    if (status == 2) {
        return LuksRun{LuksOutcome::WrongKey, kLuksWrongKeyReason};
    }
    const std::string line = last_line(output);
    return failed("cryptsetup failed with exit status " + std::to_string(status) +
                  (line.empty() ? "" : ": " + line));
}

} // namespace vermilion
