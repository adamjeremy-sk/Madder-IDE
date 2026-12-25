// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A stand-in IDE for the guard's crash test, a program of its own: it registers with the guard
// through the IDE's real client, installs the real crash handler on its crash pipe, opens the
// container it is given, and crashes when its standard input says "crash".

#include <gio/gio.h>
#include <glib-unix.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "project/crash_pipe.h"
#include "project/guard_client.h"
#include "project/madder_program.h"

namespace {

void say(const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
}

gboolean on_input(int fd, GIOCondition, gpointer) {
    char line[16] = {};
    if (::read(fd, line, sizeof line - 1) > 0 && std::string(line).rfind("crash", 0) == 0) {
        volatile int* nowhere = nullptr;
        *nowhere = 1; // SIGSEGV, through the crash handler
    }
    std::exit(0); // the test closed its end, or asked nothing it knows
}

} // namespace

// Usage: madder_guard_test_ide BUS FILE DEVICE INODE LOOP CLEARTEXT MOUNT DIGITS FS_UUID
int main(int argc, char** argv) {
    vermilion::set_program(madder::madder_program()); // as the IDE does, first of all
    if (argc != 10) {
        return 2;
    }
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0); // as the IDE does: no core dump of the crash
    const struct rlimit no_core {
        0, 0
    };
    ::setrlimit(RLIMIT_CORE, &no_core);
    GDBusConnection* bus = g_dbus_connection_new_for_address_sync(
        argv[1],
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
    if (bus == nullptr) {
        return 3;
    }
    madder::GuardContainer container;
    container.file = argv[2];
    container.device = std::strtoull(argv[3], nullptr, 10);
    container.inode = std::strtoull(argv[4], nullptr, 10);
    container.loop = argv[5];
    container.cleartext = argv[6];
    container.filesystem = argv[6];
    container.mount = argv[7];
    container.digits = argv[8];
    container.fs_uuid = argv[9];
    std::unique_ptr<madder::GuardClient> client;
    madder::GuardClientEvents on;
    on.crash_pipe = [](int fd) {
        if (!madder::install_crash_handler(fd)) {
            say("no crash handler");
        }
    };
    on.registered = [&client, &container] {
        say(client->container_opened(container) ? "opened" : "not opened");
    };
    on.refused = [](const std::string&, const std::string& reason) { say("refused " + reason); };
    madder::GuardIde ide;
    ide.version = "9.9-crash";
    client = std::make_unique<madder::GuardClient>(bus, ide, std::move(on));
    g_unix_fd_add(STDIN_FILENO, static_cast<GIOCondition>(G_IO_IN | G_IO_HUP), on_input, nullptr);
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_main_loop_run(loop);
    return 0;
}
