// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the hand-over of a file inside an encrypted project (EncryptedHandOver) and of GTK's
// recent entry taken out (forget_recent_file), on a real display (the tests skip without one) and
// the session bus, with a stand-in `vermilion-ide` that notes how it was started and what it was
// asked to open (stand_in_ide.cpp). Every XDG folder is the test's own.

#include <gio/gio.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <signal.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "core/editor_program.h"
#include "core/encrypted_messages.h"
#include "core/encrypted_place.h"
#include "core/open_arguments.h"
#include "core/recovery_store.h"
#include "core/text_scan.h"
#include "ui/encrypted_hand_over.h"
#include "ui/file_opener.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/string.h"
#include "ui/ide_open.h"
#include "ui/recent_forget.h"

namespace {

namespace fs = std::filesystem;
using vermilion::EncryptedPlace;
using vermilion::RecoveryProgram;
using vermilion::ui::EncryptedHandOver;
using Strings = std::vector<std::string>;

bool g_display = false;
int g_criticals = 0;        // GTK's critical warnings, which no test may cause
GTestDBus* g_bus = nullptr; // the tests' session bus, kept until the program ends
const EncryptedPlace kPlace{"/home/tester/0f3a7c1e.pvp", "0f3a7c1e"};

// The script put where the IDE is looked for: one file NAME.PID.args per start, with the number of
// its arguments and the arguments, then what its standard input is, written whole before it
// appears; then `before`; then it becomes the stand-in IDE (with the same PID), which notes what
// it is asked to open in the file `opened`.
std::string ide_script(const fs::path& opened, const std::string& before = "") {
    return "#!/bin/sh\n{ echo \"$#\" \"$@\"; readlink /proc/self/fd/0; } > \"$0.$$.tmp\"\n"
           "mv \"$0.$$.tmp\" \"$0.$$.args\"\n" +
           before + "VERMILION_TEST_OPENED='" + opened.string() +
           "' exec '" VERMILION_STAND_IN_IDE "' > /dev/null 2>&1\n";
}

// Whether a process owns the IDE's name on the session bus.
bool ide_running() {
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    GVariant* owned =
        bus == nullptr
            ? nullptr
            : g_dbus_connection_call_sync(
                  bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                  "NameHasOwner", g_variant_new("(s)", vermilion::kIdeApplicationId),
                  G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    gboolean running = FALSE;
    if (owned != nullptr) {
        g_variant_get(owned, "(b)", &running);
        g_variant_unref(owned);
    }
    if (bus != nullptr) {
        g_object_unref(bus);
    }
    return running != FALSE;
}

std::string& test_root() {
    static std::string root;
    return root;
}

bool pump_until(const std::function<bool()>& done, int limit_ms) {
    const gint64 end = g_get_monotonic_time() + static_cast<gint64>(limit_ms) * 1000;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

std::string uri_of(const std::string& path) {
    return vermilion::gtkx::take_string(g_filename_to_uri(path.c_str(), nullptr, nullptr));
}

// What a file dialog does when it returns a file: the file goes on GTK's recent list.
void add_recent(const std::string& path) {
    GtkRecentData data{nullptr,
                       nullptr,
                       const_cast<char*>("text/plain"),
                       const_cast<char*>("vermilion-test"),
                       const_cast<char*>("true %u"),
                       nullptr,
                       FALSE};
    gtk_recent_manager_add_full(gtk_recent_manager_get_default(), uri_of(path).c_str(), &data);
}

bool in_recent(const std::string& path) {
    return gtk_recent_manager_has_item(gtk_recent_manager_get_default(), uri_of(path).c_str()) !=
           FALSE;
}

class HandOverTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        std::unique_ptr<gchar, decltype(&g_free)> folder(
            g_dir_make_tmp("vermilion-hand-over-XXXXXX", nullptr), &g_free);
        if (folder) {
            test_root() = folder.get();
            for (const char* name :
                 {"XDG_DATA_HOME", "XDG_STATE_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME"}) {
                g_setenv(name, (test_root() + "/" + name).c_str(), TRUE);
            }
        }
        // A session bus of the tests' own, up before GTK starts, so that GTK, the hand-over and
        // the stand-in IDE all use it and nothing reaches the person's own session or IDE, even
        // with tests run side by side. g_test_dbus_up() unsets DISPLAY, which is put back.
        const std::string display = g_getenv("DISPLAY") != nullptr ? g_getenv("DISPLAY") : "";
        std::unique_ptr<gchar, decltype(&g_free)> daemon(g_find_program_in_path("dbus-daemon"),
                                                         &g_free);
        if (daemon) {
            g_bus = g_test_dbus_new(G_TEST_DBUS_NONE);
            g_test_dbus_up(g_bus);
        }
        if (!display.empty()) {
            g_setenv("DISPLAY", display.c_str(), TRUE);
        }
        g_display = gtk_init_check();
        g_log_set_handler(
            "Gtk", static_cast<GLogLevelFlags>(G_LOG_LEVEL_CRITICAL | G_LOG_FLAG_FATAL),
            [](const char* domain, GLogLevelFlags level, const char* message, gpointer) {
                ++g_criticals;
                g_log_default_handler(domain, level, message, nullptr);
            },
            nullptr);
    }

    // The bus goes without waiting for GTK to let go of its connection, which it never does.
    static void TearDownTestSuite() {
        if (g_bus != nullptr) {
            GDBusConnection* session = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
            if (session != nullptr) {
                g_dbus_connection_set_exit_on_close(session, FALSE);
                g_object_unref(session);
            }
            g_test_dbus_stop(g_bus);
        }
        std::error_code error;
        fs::remove_all(test_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        if (g_bus == nullptr) {
            GTEST_SKIP() << "no dbus-daemon for a session bus of the tests' own";
        }
        static int counter = 0;
        dir_ = fs::path(test_root()) / ("case" + std::to_string(++counter));
        fs::create_directories(dir_ / "bin");
        fs::create_directories(dir_ / "project");
        file_ = (dir_ / "project/a.txt").string();
        std::ofstream(file_) << "secret\n";
    }

    // Every stand-in IDE ends, and its name leaves the bus, before the next test.
    void TearDown() override {
        if (!g_display || g_bus == nullptr) {
            return; // skipped
        }
        std::error_code error;
        for (const fs::directory_entry& entry : fs::directory_iterator(dir_ / "bin", error)) {
            if (entry.path().extension() == ".args") {
                const std::string pid = entry.path().stem().extension().string().substr(1);
                ::kill(static_cast<pid_t>(g_ascii_strtoll(pid.c_str(), nullptr, 10)), SIGTERM);
            }
        }
        if (running_) {
            g_subprocess_force_exit(running_.get());
        }
        EXPECT_TRUE(pump_until([] { return !ide_running(); }, 5000));
        EXPECT_EQ(g_criticals, 0);
    }

    // Puts the script `script` where the IDE is looked for, in the folder bin of the test.
    void install_ide(const std::string& script) {
        const fs::path ide = dir_ / "bin/vermilion-ide";
        std::ofstream(ide) << script;
        fs::permissions(ide, fs::perms::owner_all);
    }
    void install_ide() { install_ide(ide_script(dir_ / "opened")); }

    // The stand-in IDE, started by the test as the person would; it owns its name once this
    // returns.
    void run_ide() {
        vermilion::gtkx::ObjectPtr<GSubprocessLauncher> launcher =
            vermilion::gtkx::ObjectPtr<GSubprocessLauncher>::adopt(
                g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_SILENCE));
        g_subprocess_launcher_setenv(launcher.get(), "VERMILION_TEST_OPENED",
                                     (dir_ / "opened").c_str(), TRUE);
        running_ = vermilion::gtkx::ObjectPtr<GSubprocess>::adopt(
            g_subprocess_launcher_spawn(launcher.get(), nullptr, VERMILION_STAND_IN_IDE, nullptr));
        ASSERT_TRUE(running_);
        ASSERT_TRUE(pump_until(ide_running, 5000));
    }

    // The URIs the stand-in IDE was asked to open, in order.
    Strings opened() const {
        Strings found;
        std::ifstream in(dir_ / "opened");
        std::string line;
        while (std::getline(in, line)) {
            found.push_back(line);
        }
        return found;
    }

    EncryptedHandOver hand_over(RecoveryProgram program, int wait_ms = vermilion::ui::kIdeWaitMs) {
        EncryptedHandOver made(
            program, EncryptedHandOver::Callbacks{
                         [this](const std::string& message) { messages_.push_back(message); },
                         [this](const std::string& message, const std::string& detail) {
                             errors_.push_back(message + " / " + detail);
                         }});
        made.set_search_path((dir_ / "bin").string());
        made.set_wait_ms(wait_ms);
        return made;
    }

    // The notes of the stand-in IDE's starts, each its lines joined by "|".
    Strings starts() const {
        Strings found;
        for (const fs::directory_entry& entry : fs::directory_iterator(dir_ / "bin")) {
            if (entry.path().extension() == ".args") {
                std::ifstream in(entry.path());
                std::string line;
                std::string joined;
                while (std::getline(in, line)) {
                    joined += (joined.empty() ? "" : "|") + line;
                }
                found.push_back(joined);
            }
        }
        return found;
    }

    fs::path dir_;
    std::string file_;
    Strings messages_;
    Strings errors_;
    vermilion::gtkx::ObjectPtr<GSubprocess> running_; // run_ide()
};

// The IDE is started with no argument at all, since every account can read a command line, and is
// handed the file's URI on the session bus.
TEST_F(HandOverTest, TheLightEditorStartsTheIdeAndHandsItTheFileOnTheBus) {
    install_ide();
    add_recent(file_);
    ASSERT_TRUE(in_recent(file_));
    const EncryptedHandOver light = hand_over(RecoveryProgram::Light);
    light.take(file_, "a.txt", kPlace);
    EXPECT_FALSE(in_recent(file_));
    ASSERT_TRUE(pump_until([this] { return !messages_.empty(); }, 10000));
    EXPECT_EQ(messages_, Strings{vermilion::handed_over_message("a.txt")});
    EXPECT_TRUE(errors_.empty());
    EXPECT_EQ(starts(), Strings{"0|/dev/null"});
    EXPECT_EQ(opened(), Strings{uri_of(file_)});
}

TEST_F(HandOverTest, AnIdeThatRunsIsHandedTheFileAndNothingIsStarted) {
    install_ide();
    run_ide();
    const EncryptedHandOver light = hand_over(RecoveryProgram::Light);
    light.take(file_, "a.txt", kPlace);
    ASSERT_TRUE(pump_until([this] { return !messages_.empty(); }, 10000));
    EXPECT_EQ(messages_, Strings{vermilion::handed_over_message("a.txt")});
    EXPECT_EQ(opened(), Strings{uri_of(file_)});
    EXPECT_TRUE(starts().empty());
}

// Without the IDE in a folder of PATH, or with one that cannot start, that does not appear on the
// bus in time, or that does not open files (an IDE from before the hand-over), the light editor
// says why.
TEST_F(HandOverTest, TheLightEditorSaysWhyItCannotHandTheFileOver) {
    const std::pair<std::string, std::string> cases[] = {
        {"", vermilion::kNoIdeReason},
        {"#!/nonexistent/interpreter\n", vermilion::ide_not_started_reason("")}, // the system's
        {ide_script(dir_ / "opened", "exit 0\n"),
         vermilion::ide_not_started_reason(vermilion::kIdeSilentReason)},
        {ide_script(dir_ / "opened", "export VERMILION_TEST_NO_OPEN=1\n"),
         vermilion::ide_refused_reason("Application does not open files")},
    };
    for (const auto& [script, why] : cases) {
        if (!script.empty()) {
            install_ide(script);
        }
        errors_.clear();
        messages_.clear();
        const EncryptedHandOver light = hand_over(RecoveryProgram::Light, 500);
        light.take(file_, "a.txt", kPlace);
        ASSERT_TRUE(pump_until([this] { return !errors_.empty(); }, 5000)) << why;
        const vermilion::OpenQuestion problem = vermilion::hand_over_error("a.txt", why);
        const std::string start = problem.message + " / " + problem.detail;
        EXPECT_EQ(errors_[0].rfind(start.substr(0, start.size() - 1), 0), 0u) << errors_[0];
        EXPECT_EQ(messages_, Strings{problem.message + "."});
    }
    EXPECT_TRUE(opened().empty());
}

TEST_F(HandOverTest, TheIdeRefusesTheFileAndStartsNothing) {
    install_ide();
    add_recent(file_);
    hand_over(RecoveryProgram::Ide).take(file_, "a.txt", kPlace);
    const vermilion::OpenQuestion refusal = vermilion::encrypted_open_refusal("a.txt", kPlace);
    EXPECT_EQ(errors_, Strings{refusal.message + " / " + refusal.detail});
    EXPECT_EQ(messages_, Strings{refusal.message + "."});
    EXPECT_FALSE(in_recent(file_));
    pump_until([] { return false; }, 200);
    EXPECT_TRUE(starts().empty());
}

// GTK adds a dialog's entry a moment after the dialog has returned the file, so an entry made
// after the file was forgotten goes too; other files keep theirs.
TEST_F(HandOverTest, AForgottenFileStaysOffTheRecentList) {
    const std::string other = (dir_ / "other.txt").string();
    vermilion::ui::forget_recent_file(file_);
    add_recent(file_);
    add_recent(other);
    ASSERT_TRUE(pump_until([this] { return !in_recent(file_); }, 5000));
    EXPECT_TRUE(in_recent(other));
}

// The whole way in, as the main window wires it: FileOpener's look finds the project, the
// hand-over gives the IDE both files, and nothing reaches state.ini, the recovery folders or the
// settings; GTK's list does not keep the file.
TEST_F(HandOverTest, NothingAboutAHandedOverFileIsWritten) {
    install_ide();
    const std::string missing = (dir_ / "project/new.txt").string();
    add_recent(file_);
    const EncryptedHandOver light = hand_over(RecoveryProgram::Light);
    int idle = 0;
    int opened = 0;
    vermilion::ui::FileOpener opener(
        nullptr, vermilion::ui::FileOpener::Callbacks{
                     [](const std::string&) {}, [](const std::string&, const std::string&) {},
                     [](const std::string&) { return false; },
                     [&opened](const std::string&, const std::string&, const vermilion::ScanResult&,
                               bool) { ++opened; },
                     [&idle] { ++idle; },
                     [&light](const std::string& path, const std::string& title,
                              const EncryptedPlace& place) { light.take(path, title, place); }});
    const std::string project = (dir_ / "project").string() + "/";
    opener.set_looker([project](const std::string& path) {
        vermilion::PathLook look = vermilion::look_at_path(path);
        if (path.rfind(project, 0) == 0) {
            look.place = kPlace;
        }
        return look;
    });
    opener.open_paths({file_, missing});
    ASSERT_TRUE(pump_until([&idle] { return idle == 1; }, 5000));
    ASSERT_TRUE(pump_until([this] { return this->opened().size() == 2; }, 10000));
    EXPECT_EQ(opened, 0);
    EXPECT_TRUE(errors_.empty());
    pump_until([] { return false; }, 400); // GTK writes its list 250 ms after a change
    for (const char* name :
         {"XDG_STATE_HOME", "XDG_CONFIG_HOME"}) { // state.ini, recovery, settings
        EXPECT_FALSE(fs::exists(fs::path(test_root()) / name)) << name;
    }
    std::ifstream xbel(fs::path(test_root()) / "XDG_DATA_HOME/recently-used.xbel");
    const std::string list((std::istreambuf_iterator<char>(xbel)),
                           std::istreambuf_iterator<char>());
    EXPECT_EQ(list.find("project"), std::string::npos);
}

} // namespace
