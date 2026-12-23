// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The program `vermilion-guard`: its early options, then the guard's service on the person's
// session bus until SIGTERM or SIGINT.

#include <gio/gio.h>
#include <glib-unix.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <memory>

#include "apps/vermilion-guard/guard_service.h"
#include "apps/vermilion-guard/x11_helper.h"
#include "core/early_option.h"
#include "core/version.h"
#include "project/system_bus.h"
#include "project/systemd_user.h"

namespace {

constexpr char kUsage[] =
    "Usage:\n  vermilion-guard\n  vermilion-guard --version\n\nWatches the encrypted projects "
    "that Vermilion's IDE has open, and locks them when\nthe computer is idle, sleeps or shuts "
    "down, when the person logs out, and when\nthe IDE ends. It runs as a service of the person's "
    "systemd user manager.\nWith --version, prints the version.\n";

gboolean quit(gpointer loop) {
    g_main_loop_quit(static_cast<GMainLoop*>(loop));
    return G_SOURCE_CONTINUE;
}

// The user manager that started the guard as its service (systemd sets INVOCATION_ID); 0 when it
// was started some other way.
pid_t user_manager() {
    return g_getenv("INVOCATION_ID") != nullptr ? ::getppid() : 0;
}

// The soft limit of open descriptors raised to the hard one (systemd gives a user service 1024 of
// 524288): a display named at a registration can push some into the guard before it is stopped.
void raise_descriptor_limit() {
    rlimit limit{};
    if (::getrlimit(RLIMIT_NOFILE, &limit) == 0 && limit.rlim_cur < limit.rlim_max) {
        limit.rlim_cur = limit.rlim_max;
        ::setrlimit(RLIMIT_NOFILE, &limit);
    }
}

} // namespace

int main(int argc, char** argv) {
    const vermilion::EarlyOption early = vermilion::early_option(argc, argv);
    if (early == vermilion::EarlyOption::Help) {
        std::fputs(kUsage, stdout);
        return 0;
    }
    if (early == vermilion::EarlyOption::Version) {
        std::printf("%s\n", vermilion::version_line("vermilion-guard").c_str());
        return 0;
    }
    if (argc == 3 && std::strcmp(argv[1], vermilion::kX11HelperOption) == 0) {
        return vermilion::run_x11_helper(argv[2]); // the X11 idle source's helper
    }
    if (argc > 1) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    // No core dump, and no other program of the person may read the guard's memory.
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    raise_descriptor_limit();
    g_autoptr(GError) error = nullptr;
    g_autoptr(GDBusConnection) session_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    const vermilion::SystemBus system_bus = vermilion::connect_system_bus();
    if (session_bus == nullptr || system_bus == nullptr) {
        std::fprintf(stderr, "vermilion-guard: %s\n",
                     session_bus == nullptr ? error->message : "the system bus cannot be reached");
        return 1;
    }
    vermilion::GuardServiceSetup setup;
    setup.session_bus = session_bus;
    setup.system_bus = system_bus.get();
    setup.uid = ::getuid();
    setup.user = g_get_user_name();
    setup.runtime_dir = g_get_user_runtime_dir();
    setup.folders = vermilion::own_trace_folders();
    setup.user_manager = user_manager();
    setup.tools = vermilion::real_lock_tools(setup.uid);
    vermilion::SecureLockServices services{vermilion::UdisksClient(system_bus.get()),
                                           std::make_shared<vermilion::SystemdUser>(session_bus)};
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    bool bus_closed = false;
    setup.system_bus_closed = [loop, &bus_closed] {
        bus_closed = true;
        g_main_loop_quit(loop);
    };
    {
        vermilion::GuardService service(std::move(setup), std::move(services));
        const vermilion::Status started = service.start();
        if (!started) {
            std::fprintf(stderr, "vermilion-guard: %s\n", started.error().message.c_str());
            g_main_loop_unref(loop);
            return 1;
        }
        // A stop only quits the loop: nothing is locked in a signal handler, and the guard never
        // relies on a stop to lock (systemd gives it about 5 s).
        g_unix_signal_add(SIGTERM, quit, loop);
        g_unix_signal_add(SIGINT, quit, loop);
        g_main_loop_run(loop);
    }
    g_main_loop_unref(loop);
    if (bus_closed) {
        // systemd starts the guard again a second later, with a new connection and delay locks.
        std::fputs("vermilion-guard: the connection to the system bus has closed\n", stderr);
        return 1;
    }
    return 0;
}
