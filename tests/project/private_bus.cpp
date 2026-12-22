// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The test's own dbus-daemon: its configuration written into a temporary folder, the daemon
// started with --print-address, and ended with its folder.

#include "private_bus.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/prctl.h>

#include <string>

namespace test_bus {

struct PrivateBus {
    std::string folder;
    std::string address;
    GSubprocess* daemon = nullptr;
};

namespace {

std::string configuration(const std::string& folder) {
    return "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
           " \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
           "<busconfig>\n"
           "  <type>session</type>\n"
           "  <listen>unix:dir=" +
           folder +
           "</listen>\n"
           "  <policy context=\"default\">\n"
           "    <allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
           "    <allow eavesdrop=\"true\"/>\n"
           "    <allow own=\"*\"/>\n"
           "  </policy>\n"
           "</busconfig>\n";
}

void end_with_parent(gpointer) {
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
}

} // namespace

PrivateBus* private_bus_up() {
    auto* bus = new PrivateBus;
    g_autofree char* folder = g_dir_make_tmp("private-bus-XXXXXX", nullptr);
    if (folder == nullptr) {
        ADD_FAILURE() << "no folder for the private bus";
        return bus;
    }
    bus->folder = folder;
    const std::string config = bus->folder + "/bus.conf";
    const std::string text = configuration(bus->folder);
    if (!g_file_set_contents(config.c_str(), text.c_str(), -1, nullptr)) {
        ADD_FAILURE() << "could not write " << config;
        return bus;
    }
    g_autoptr(GSubprocessLauncher) launcher =
        g_subprocess_launcher_new(static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE));
    g_subprocess_launcher_set_child_setup(launcher, end_with_parent, nullptr, nullptr);
    const std::string option = "--config-file=" + config;
    g_autoptr(GError) error = nullptr;
    bus->daemon = g_subprocess_launcher_spawn(launcher, &error, "dbus-daemon", option.c_str(),
                                              "--print-address", "--nofork", nullptr);
    if (bus->daemon == nullptr) {
        ADD_FAILURE() << "could not start dbus-daemon: " << error->message;
        return bus;
    }
    g_autoptr(GDataInputStream) lines =
        g_data_input_stream_new(g_subprocess_get_stdout_pipe(bus->daemon));
    g_autofree char* line = g_data_input_stream_read_line(lines, nullptr, nullptr, nullptr);
    if (line == nullptr || line[0] == '\0') {
        ADD_FAILURE() << "dbus-daemon gave no address";
        return bus;
    }
    bus->address = line;
    return bus;
}

const char* private_bus_address(const PrivateBus* bus) {
    return bus != nullptr ? bus->address.c_str() : "";
}

void private_bus_down(PrivateBus* bus) {
    if (bus == nullptr) {
        return;
    }
    if (bus->daemon != nullptr) {
        g_subprocess_send_signal(bus->daemon, SIGTERM);
        g_subprocess_wait(bus->daemon, nullptr, nullptr);
        g_object_unref(bus->daemon);
    }
    if (!bus->folder.empty()) {
        if (GDir* dir = g_dir_open(bus->folder.c_str(), 0, nullptr)) {
            while (const char* name = g_dir_read_name(dir)) {
                g_remove((bus->folder + "/" + name).c_str());
            }
            g_dir_close(dir);
        }
        g_rmdir(bus->folder.c_str());
    }
    delete bus;
}

} // namespace test_bus
