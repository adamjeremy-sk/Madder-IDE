// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests that SaveController's look before a close or a quit has its time limit, on a real display.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "core/document_list.h"
#include "core/external_change.h"
#include "core/text_scan.h"
#include "test_resource.h"
#include "ui/document_tabs.h"
#include "ui/file_probe.h"
#include "ui/look_limit.h"
#include "ui/save_controller.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::FileLook;
using vermilion::ScanResult;
using vermilion::ui::DocumentTabs;
using vermilion::ui::kLookLimitMs;
using vermilion::ui::SaveController;

bool g_display = false;

// The limit these tests give a look that never answers, instead of the program's five seconds.
constexpr unsigned kShortLimitMs = 300;
static_assert(kLookLimitMs == 5000, "the program's limit is five seconds (Adam, 2026-12-11)");

// The test's own folder: the cache (the scheme file is written there) and the file it opens.
std::string& test_root() {
    static std::string root;
    return root;
}

// Runs the main loop until `done` returns true, for at most `limit_ms`.
bool pump_until(const std::function<bool()>& done, int limit_ms) {
    const gint64 end = g_get_monotonic_time() + static_cast<gint64>(limit_ms) * 1000;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

// What a FileProbe finds in the file at path, as the window gets it before the file opens: the
// scan with its bytes and the file's time.
ScanResult probe(const std::string& path) {
    std::optional<ScanResult> found;
    vermilion::ui::FileProbe reading(
        path,
        vermilion::ui::FileProbe::Callbacks{
            [](int) {},
            [&found](const vermilion::ui::FileProbe::Result& result) { found = result.scan; }});
    EXPECT_TRUE(pump_until([&found] { return found.has_value(); }, 5000));
    return found.value_or(ScanResult{});
}

// Milliseconds since `start_us` (g_get_monotonic_time()).
gint64 ms_since(gint64 start_us) {
    return (g_get_monotonic_time() - start_us) / 1000;
}

class SaveLookTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-save-look-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            test_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", test_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    static void TearDownTestSuite() {
        std::error_code error;
        fs::remove_all(test_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        DocumentTabs::Callbacks tab_callbacks{
            [] {},
            [](DocumentId) {},
            [](const std::string&) {},
            [](const std::string&, const std::string&) {},
            [](DocumentId, vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
            [](DocumentId) {},
            {}};
        tabs_ = std::make_unique<DocumentTabs>(list_, std::move(tab_callbacks));
    }

    void TearDown() override {
        controller_.reset();
        tabs_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // Callbacks whose look answers `answer` at once, or never when `answer` is empty (the stuck
    // disk of LB-3), keeping every unanswered call in waiting_.
    SaveController::Callbacks callbacks(std::optional<FileLook> answer) {
        SaveController::Callbacks callbacks;
        callbacks.changed = [] {};
        callbacks.message = [](const std::string&) {};
        callbacks.error = [](const std::string&, const std::string&) {};
        callbacks.look = [this, answer](DocumentId, std::function<void(FileLook)> done) {
            ++looks_;
            if (answer.has_value()) {
                done(*answer);
            } else {
                waiting_.push_back(std::move(done));
            }
        };
        return callbacks;
    }

    // Makes the controller with such callbacks and the tests' short limit.
    void make_controller(std::optional<FileLook> answer) {
        controller_ = std::make_unique<SaveController>(parent_, list_, *tabs_, callbacks(answer),
                                                       kShortLimitMs);
    }

    // Opens a clean file of a few lines and waits until its load has ended.
    DocumentId open_clean_file() {
        const std::string bytes = "one\ntwo\n";
        const std::string path = (fs::path(test_root()) / "clean.txt").string();
        {
            std::ofstream out(path, std::ios::binary);
            out << bytes;
        }
        const std::optional<DocumentId> id = tabs_->add_file(path, "clean.txt", probe(path));
        EXPECT_TRUE(id.has_value());
        EXPECT_TRUE(pump_until(
            [&] {
                const vermilion::ui::EditorPage* page = tabs_->editor(*id); // borrowed
                return page != nullptr && !page->loading();
            },
            5000));
        return *id;
    }

    GtkWindow* parent_ = nullptr;
    DocumentList list_;
    std::unique_ptr<DocumentTabs> tabs_;                 // after list_, which it uses
    std::unique_ptr<SaveController> controller_;         // after tabs_, which it uses
    std::vector<std::function<void(FileLook)>> waiting_; // the looks that never answer
    int looks_ = 0;
};

TEST_F(SaveLookTest, QuittingWithAStuckLookQuitsAfterTheLimit) {
    make_controller(std::nullopt);
    open_clean_file();
    bool quit = false;
    const gint64 start = g_get_monotonic_time();
    controller_->ask_before_quit([&] { quit = true; });
    EXPECT_TRUE(pump_until([&] { return quit; }, 5000));
    EXPECT_GE(ms_since(start), static_cast<gint64>(kShortLimitMs) - 50);
    EXPECT_EQ(looks_, 1);
}

TEST_F(SaveLookTest, QuittingWithAnAnsweredLookQuitsAtOnce) {
    make_controller(FileLook::Same);
    open_clean_file();
    bool quit = false;
    const gint64 start = g_get_monotonic_time();
    controller_->ask_before_quit([&] { quit = true; });
    EXPECT_TRUE(pump_until([&] { return quit; }, 2000));
    EXPECT_LT(ms_since(start), 2000);
    EXPECT_EQ(looks_, 1);
}

TEST_F(SaveLookTest, ClosingATabWithAStuckLookClosesItAfterTheLimit) {
    make_controller(std::nullopt);
    const DocumentId id = open_clean_file();
    const gint64 start = g_get_monotonic_time();
    controller_->request_close(id);
    EXPECT_TRUE(pump_until([&] { return list_.find(id) == nullptr; }, 5000));
    EXPECT_GE(ms_since(start), static_cast<gint64>(kShortLimitMs) - 50);
    EXPECT_EQ(looks_, 1);
}

// The program names no limit, so it gets kLookLimitMs, which is not over after a second.
TEST_F(SaveLookTest, TheProgramsLimitIsNotOverAfterASecond) {
    controller_ = std::make_unique<SaveController>(parent_, list_, *tabs_, callbacks(std::nullopt));
    open_clean_file();
    bool quit = false;
    controller_->ask_before_quit([&] { quit = true; });
    EXPECT_FALSE(pump_until([&] { return quit; }, 1000));
    EXPECT_EQ(looks_, 1);
}

} // namespace
