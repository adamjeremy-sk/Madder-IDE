// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's test servers: Xvfb and a headless sway spawned as children that die with the test,
// waited for until they accept clients, and killed at the end.

#include "test_server.h"

#include <fcntl.h>
#include <glib.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace guard_test {
namespace {

constexpr int kServerStartMs = 10000;

void die_with_the_test(gpointer /*data*/) {
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
}

// The line `fd` gives within kServerStartMs, without its newline; empty when none came.
std::string read_line(int fd) {
    std::string line;
    const gint64 end = g_get_monotonic_time() + gint64{kServerStartMs} * 1000;
    while (g_get_monotonic_time() < end) {
        pollfd wait{fd, POLLIN, 0};
        if (::poll(&wait, 1, 100) <= 0) {
            continue;
        }
        char c = 0;
        const ssize_t got = ::read(fd, &c, 1);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0 || c == '\n') {
            return got <= 0 ? std::string() : line;
        }
        line.push_back(c);
    }
    return {};
}

// The path of a Wayland socket in `folder` ("wayland-N", not its lock file), or empty.
std::string wayland_socket_in(const std::string& folder) {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("wayland-", 0) == 0 && entry.is_socket(error)) {
            return entry.path().string();
        }
    }
    return {};
}

} // namespace

bool installed(const std::string& program) {
    g_autofree char* path = g_find_program_in_path(program.c_str());
    return path != nullptr;
}

int open_sockets() {
    std::error_code error;
    int count = 0;
    for (auto entry = std::filesystem::directory_iterator("/proc/self/fd", error);
         !error && entry != std::filesystem::directory_iterator(); entry.increment(error)) {
        std::error_code unreadable;
        const std::string target = std::filesystem::read_symlink(entry->path(), unreadable);
        count += target.rfind("socket:", 0) == 0 ? 1 : 0;
    }
    return count;
}

TestServer::~TestServer() {
    end();
}

bool TestServer::spawn(const std::vector<std::string>& argv, char** environment, int pass_fd) {
    std::vector<char*> args;
    for (const std::string& arg : argv) {
        args.push_back(const_cast<char*>(arg.c_str()));
    }
    args.push_back(nullptr);
    const gint source_fds[] = {pass_fd};
    const gint target_fds[] = {3};
    const bool passing = pass_fd >= 0;
    GPid pid = 0;
    g_autoptr(GError) error = nullptr;
    const auto flags =
        static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD |
                                 G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL);
    if (!g_spawn_async_with_pipes_and_fds(
            nullptr, args.data(), environment, flags, die_with_the_test, nullptr, -1, -1, -1,
            passing ? source_fds : nullptr, passing ? target_fds : nullptr, passing ? 1 : 0, &pid,
            nullptr, nullptr, nullptr, &error)) {
        return false;
    }
    pid_ = pid;
    return true;
}

std::string TestServer::start_xvfb() {
    int ready[2];
    if (::pipe2(ready, O_CLOEXEC) != 0) {
        return {};
    }
    g_auto(GStrv) environment = g_get_environ();
    const bool spawned = spawn({"Xvfb", "-displayfd", "3", "-nolisten", "tcp", "-nolisten", "unix",
                                "-noreset", "-screen", "0", "640x480x24"},
                               environment, ready[1]);
    ::close(ready[1]);
    const std::string number = spawned ? read_line(ready[0]) : std::string();
    ::close(ready[0]);
    return number.empty() ? std::string() : ":" + number;
}

std::string TestServer::start_sway(const std::string& runtime_dir) {
    const std::string config = runtime_dir + "/sway.config";
    std::ofstream(config) << "xwayland disable\n";
    g_auto(GStrv) environment = g_get_environ();
    const char* const settings[][2] = {{"XDG_RUNTIME_DIR", runtime_dir.c_str()},
                                       {"WLR_BACKENDS", "headless"},
                                       {"WLR_LIBINPUT_NO_DEVICES", "1"},
                                       {"WLR_RENDERER", "pixman"}};
    for (const auto& setting : settings) {
        environment = g_environ_setenv(environment, setting[0], setting[1], TRUE);
    }
    for (const char* name : {"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY", "SWAYSOCK"}) {
        environment = g_environ_unsetenv(environment, name);
    }
    if (!spawn({"sway", "-c", config}, environment, -1)) {
        return {};
    }
    const gint64 end = g_get_monotonic_time() + gint64{kServerStartMs} * 1000;
    while (g_get_monotonic_time() < end) {
        const std::string socket = wayland_socket_in(runtime_dir);
        if (!socket.empty()) {
            return socket;
        }
        g_usleep(20 * 1000);
    }
    return {};
}

bool TestServer::start_compositor(const std::string& socket) {
    g_auto(GStrv) environment = g_get_environ();
    if (!spawn({VERMILION_GUARD_TEST_COMPOSITOR, socket}, environment, -1)) {
        return false;
    }
    const gint64 end = g_get_monotonic_time() + gint64{kServerStartMs} * 1000;
    while (!g_file_test(socket.c_str(), G_FILE_TEST_EXISTS)) {
        if (g_get_monotonic_time() >= end) {
            return false;
        }
        g_usleep(10 * 1000);
    }
    return true;
}

void TestServer::send(int signal) {
    if (pid_ > 0) {
        ::kill(pid_, signal);
    }
}

void TestServer::pause(bool paused) {
    if (pid_ > 0) {
        ::kill(pid_, paused ? SIGSTOP : SIGCONT);
    }
}

void TestServer::end() {
    if (pid_ > 0) {
        ::kill(pid_, SIGKILL);
        ::waitpid(pid_, nullptr, 0);
        pid_ = -1;
    }
}

bool SilentSocket::listen(const std::string& name, bool abstract) {
    close();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::size_t at = abstract ? 1 : 0; // an abstract name starts with a NUL
    if (name.size() + at >= sizeof address.sun_path) {
        return false;
    }
    std::memcpy(address.sun_path + at, name.data(), name.size());
    const auto size = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + at + name.size());
    fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ < 0 || ::bind(fd_, reinterpret_cast<const sockaddr*>(&address), size) != 0 ||
        ::listen(fd_, 8) != 0) {
        close();
        return false;
    }
    return true;
}

void SilentSocket::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void ServerFolderTest::SetUp() {
    std::string made = std::string(g_get_tmp_dir()) + "/vermilion-idle-XXXXXX";
    ASSERT_NE(g_mkdtemp(made.data()), nullptr); // mode 0700
    root_ = std::filesystem::canonical(made).string();
}

void ServerFolderTest::TearDown() {
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
}

} // namespace guard_test
