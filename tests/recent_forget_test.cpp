// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of GTK's recent entry taken out (forget_recent_file), and that nothing is written about a
// file inside an encrypted project, on a real display (the tests skip without one). Every XDG
// folder is the test's own.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "core/encrypted_messages.h"
#include "core/encrypted_place.h"
#include "core/open_arguments.h"
#include "core/text_scan.h"
#include "ui/file_opener.h"
#include "ui/gtkx/string.h"
#include "ui/recent_forget.h"

namespace {

namespace fs = std::filesystem;
using vermilion::EncryptedPlace;

bool g_display = false;
int g_criticals = 0; // GTK's critical warnings, which no test may cause
const EncryptedPlace kPlace{"/home/tester/0f3a7c1e.madder", "0f3a7c1e"};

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

class RecentForgetTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        std::unique_ptr<gchar, decltype(&g_free)> folder(
            g_dir_make_tmp("vermilion-recent-forget-XXXXXX", nullptr), &g_free);
        if (folder) {
            test_root() = folder.get();
            for (const char* name :
                 {"XDG_DATA_HOME", "XDG_STATE_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME"}) {
                g_setenv(name, (test_root() + "/" + name).c_str(), TRUE);
            }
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

    static void TearDownTestSuite() {
        std::error_code error;
        fs::remove_all(test_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        static int counter = 0;
        dir_ = fs::path(test_root()) / ("case" + std::to_string(++counter));
        fs::create_directories(dir_ / "project");
        file_ = (dir_ / "project/a.txt").string();
        std::ofstream(file_) << "secret\n";
    }

    void TearDown() override { EXPECT_EQ(g_criticals, 0); }

    fs::path dir_;
    std::string file_;
};

// GTK adds a dialog's entry a moment after the dialog has returned the file, so an entry made
// after the file was forgotten goes too; other files keep theirs.
TEST_F(RecentForgetTest, AForgottenFileStaysOffTheRecentList) {
    const std::string other = (dir_ / "other.txt").string();
    vermilion::ui::forget_recent_file(file_);
    add_recent(file_);
    add_recent(other);
    ASSERT_TRUE(pump_until([this] { return !in_recent(file_); }, 5000));
    EXPECT_TRUE(in_recent(other));
}

// The way in, as the main window wires it: FileOpener's look finds the project, both files are
// refused, and nothing reaches state.ini, the recovery folders or the settings; GTK's list does not
// keep the file.
TEST_F(RecentForgetTest, NothingAboutAFileInAnEncryptedProjectIsWritten) {
    const std::string missing = (dir_ / "project/new.txt").string();
    add_recent(file_);
    int idle = 0;
    int opened = 0;
    std::vector<std::string> refused;
    vermilion::ui::FileOpener opener(
        nullptr, vermilion::ui::FileOpener::Callbacks{
                     [](const std::string&) {}, [](const std::string&, const std::string&) {},
                     [](const std::string&) { return false; },
                     [&opened](const std::string&, const std::string&, const vermilion::ScanResult&,
                               bool) { ++opened; },
                     [&idle] { ++idle; },
                     [&refused](const std::string& path, const std::string& title,
                                const EncryptedPlace& place) {
                         vermilion::ui::forget_recent_file(path);
                         refused.push_back(vermilion::encrypted_open_refusal(title, place).detail);
                     }});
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
    EXPECT_EQ(opened, 0);
    ASSERT_EQ(refused.size(), 2u);
    EXPECT_NE(refused[0].find("a.txt"), std::string::npos);
    EXPECT_NE(refused[1].find("new.txt"), std::string::npos);
    EXPECT_FALSE(fs::exists(missing));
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
