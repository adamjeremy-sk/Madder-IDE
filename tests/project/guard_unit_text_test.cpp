// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's unit text, of telling a unit the IDE wrote from any other, and of the real
// places of the install.

#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/last_tabs.h"
#include "project/guard_install.h"
#include "project/guard_install_lock.h"

namespace {

using vermilion::guard_unit_text;
using vermilion::is_guard_unit_text;
using vermilion::Result;

// The unit as the spec dictates it, with `condition` as the program its ExecCondition tests and
// `exec` as its ExecStart's value.
std::string unit_with(const std::string& condition, const std::string& exec) {
    return "[Unit]\n"
           "Description=Vermilion Editor's guard of encrypted projects\n"
           "StartLimitIntervalSec=0\n"
           "\n"
           "[Service]\n"
           "ExecCondition=:/usr/bin/test -x " +
           condition +
           "\n"
           "ExecStart=" +
           exec +
           "\n"
           "Restart=always\n"
           "RestartSec=1\n"
           "\n"
           "[Install]\n"
           "WantedBy=default.target\n";
}

// The same with `program` in both places.
std::string unit_of(const std::string& program) {
    return unit_with(program, program);
}

TEST(GuardUnitTextTest, IsTheSpecsUnitWithTheGuardQuoted) {
    const Result<std::string> text = guard_unit_text("/opt/vermilion/vermilion-guard");
    ASSERT_TRUE(text.is_ok());
    EXPECT_EQ(text.value(), unit_of("\"/opt/vermilion/vermilion-guard\""));
}

TEST(GuardUnitTextTest, QuotesWhatSystemdReadsAsItIsAndDoublesAPercent) {
    const std::vector<std::pair<std::string, std::string>> table = {
        {"/home/a/My Apps/vermilion-guard", "/home/a/My Apps/vermilion-guard"},
        {"/home/a/100%/vermilion-guard", "/home/a/100%%/vermilion-guard"},
        {"/home/a/%h%%/g", "/home/a/%%h%%%%/g"},
        // No variable is expanded: in a program's path never, in the condition by its ":".
        {"/home/a/$HOME/${USER}/$$/g", "/home/a/$HOME/${USER}/$$/g"},
        {"/home/\xc3\xa9t\xc3\xa9/g", "/home/\xc3\xa9t\xc3\xa9/g"},
        {"/home/a;b/-@+!:/g", "/home/a;b/-@+!:/g"},
        {"/home/a/..b/c../g", "/home/a/..b/c../g"}, // dots in a name, not a ".." part
    };
    for (const auto& [program, escaped] : table) {
        const Result<std::string> text = guard_unit_text(program);
        ASSERT_TRUE(text.is_ok()) << program;
        EXPECT_EQ(text.value(), unit_of("\"" + escaped + "\"")) << program;
    }
}

TEST(GuardUnitTextTest, RefusesAPathThatSystemdRefusesOrReadsOtherwise) {
    const std::vector<std::string> table = {
        "",
        "vermilion-guard",
        "bin/vermilion-guard",
        "/opt/vermilion/",
        std::string("/opt/a\"b/g"),
        "/opt/a'b/g",
        "/opt/a\\b/g",
        "/opt/a\nExecStartPre=/bin/evil\n/g",
        "/opt/a\tb/g",
        "/opt/a\x01/g",
        "/opt/a\x7f/g",
        "/opt/\xff\xfe/g",
        std::string("/opt/a\0b/g", 10),
        "/opt/a/../g", // not the path it looks like, through a link
        "/opt/a/..",
        "/opt/a/g ",
    };
    for (const std::string& program : table) {
        const Result<std::string> text = guard_unit_text(program);
        ASSERT_FALSE(text.is_ok()) << program;
        EXPECT_EQ(text.error().message, vermilion::kGuardPathReason);
    }
}

TEST(GuardUnitTextTest, KnowsTheUnitsItWritesFromAnyOther) {
    for (const char* program :
         {"/opt/vermilion/vermilion-guard", "/home/a/My Apps/g", "/home/a/100%/%%g"}) {
        EXPECT_TRUE(is_guard_unit_text(guard_unit_text(program).value())) << program;
    }
    const std::string ours = guard_unit_text("/opt/g").value();
    std::string unconditioned = ours;
    const std::string condition = "ExecCondition=:/usr/bin/test -x \"/opt/g\"\n";
    unconditioned.erase(unconditioned.find(condition), condition.size());
    const std::vector<std::string> others = {
        "",
        unit_of("/opt/g"),                              // unquoted
        unit_of("\"/opt/100%/g\""),                     // a single % is not what it writes
        unit_of("\"/opt/a\"b/g\""),                     // a quote inside
        unit_of("\"relative/g\""),                      // not absolute
        unit_with("\"/opt/g\"", "\"/opt/g\" --option"), // an argument added
        unit_with("\"/opt/h\"", "\"/opt/g\""),          // the condition names another program
        unconditioned,                                  // the condition's line gone
        ours.substr(0, ours.size() - 1),                // its last line feed gone
        ours + "\n",                                    // a line added at the end
        "# mine\n" + ours,                              // a line added at the start
        ours.substr(0, ours.find("Restart=")) + "Restart=no\nRestartSec=1\n\n[Install]\n"
                                                "WantedBy=default.target\n",
    };
    for (const std::string& text : others) {
        EXPECT_FALSE(is_guard_unit_text(text)) << text;
    }
}

// systemd's own reading of the unit, by `systemd-analyze --user verify` in folders of the test's
// own: it takes it for a program whose path holds a space, a % and a $, and refuses one whose
// condition's line it cannot read. Skipped where systemd-analyze is missing or cannot tell.
TEST(GuardUnitTextTest, SystemdTakesTheUnit) {
    g_autofree char* analyze = g_find_program_in_path("systemd-analyze");
    g_autofree char* folder = g_dir_make_tmp("vermilion-guard-XXXXXX", nullptr);
    ASSERT_NE(folder, nullptr);
    const std::string root(folder);
    g_auto(GStrv) environment = g_get_environ();
    for (const char* name : {"HOME", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_DATA_HOME"}) {
        environment = g_environ_setenv(environment, name, folder, TRUE);
    }
    const auto takes = [&](const std::string& text) {
        const std::string unit = root + "/vermilion-guard.service";
        EXPECT_TRUE(g_file_set_contents(unit.c_str(), text.c_str(), -1, nullptr));
        const char* argv[] = {analyze, "--user", "--man=no", "verify", unit.c_str(), nullptr};
        gint status = -1;
        return g_spawn_sync(folder, const_cast<char**>(argv), environment,
                            static_cast<GSpawnFlags>(G_SPAWN_STDOUT_TO_DEV_NULL |
                                                     G_SPAWN_STDERR_TO_DEV_NULL),
                            nullptr, nullptr, nullptr, nullptr, &status, nullptr) &&
               g_spawn_check_wait_status(status, nullptr);
    };
    const std::string apps = root + "/My 100% ${USER} a$$b Apps";
    const std::string program = apps + "/vermilion-guard";
    ASSERT_EQ(g_mkdir(apps.c_str(), 0700), 0);
    ASSERT_TRUE(g_file_set_contents(program.c_str(), "#!/bin/sh\n", -1, nullptr));
    ASSERT_EQ(g_chmod(program.c_str(), 0700), 0);
    const std::string text = guard_unit_text(program).value();
    std::string broken = text;
    broken.replace(broken.find(":/usr/bin/test"), 2, ":"); // no absolute path
    const bool can_tell =
        analyze != nullptr && takes("[Service]\nExecStart=/bin/true\n") && !takes(broken);
    const bool taken = can_tell && takes(text);
    std::filesystem::remove_all(root);
    if (!can_tell) {
        GTEST_SKIP() << "systemd-analyze cannot verify a unit here";
    }
    EXPECT_TRUE(taken);
}

TEST(GuardUnitTextTest, TheRealPlacesAreTheUserManagersAndThePersons) {
    const vermilion::GuardInstallPlaces places =
        vermilion::guard_install_places("/opt/vermilion/vermilion-guard");
    EXPECT_EQ(places.packaged_unit, "/usr/lib/systemd/user/vermilion-guard.service");
    EXPECT_EQ(places.unit_folder, std::string(g_get_home_dir()) + "/.local/share/systemd/user");
    EXPECT_EQ(places.guard_program, "/opt/vermilion/vermilion-guard");
    EXPECT_EQ(places.state_path, vermilion::default_state_path());
    EXPECT_EQ(places.uid, ::getuid());
}

// The install's lock is named from XDG_RUNTIME_DIR as it is at the call, else from GLib's own
// fallback, the cache folder, which naming it does not make (S2-O1: no test writes outside its
// folder, whatever the environment).
TEST(GuardUnitTextTest, TheInstallLockIsInTheRuntimeFolderOrElseTheCacheFolder) {
    const char* was = g_getenv("XDG_RUNTIME_DIR");
    const std::optional<std::string> saved =
        was != nullptr ? std::optional<std::string>(was) : std::nullopt;
    g_setenv("XDG_RUNTIME_DIR", "/run/user/4242", TRUE);
    EXPECT_EQ(vermilion::guard_install_lock_path(), "/run/user/4242/vermilion/guard-install.lock");
    const std::string cache = std::string(g_get_user_cache_dir()) + "/vermilion/guard-install.lock";
    // Empty or not absolute is as unset, by the XDG Base Directory specification.
    for (const char* unusable : {"", "run/user/4242"}) {
        g_setenv("XDG_RUNTIME_DIR", unusable, TRUE);
        EXPECT_EQ(vermilion::guard_install_lock_path(), cache) << unusable;
    }
    g_unsetenv("XDG_RUNTIME_DIR");
    EXPECT_EQ(vermilion::guard_install_lock_path(), cache);
    if (saved) {
        g_setenv("XDG_RUNTIME_DIR", saved->c_str(), TRUE);
    }
}

} // namespace
