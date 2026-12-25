// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the tests of a save and of its file read back share (LB-49): a document in a tab, the real
// SaveController, a disk that keeps something else or answers late, and the questions on the
// screen.

#pragma once

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "core/document_list.h"
#include "core/external_change.h"
#include "core/external_messages.h"
#include "core/save_messages.h"
#include "core/saved_check.h"
#include "core/settings_file.h"
#include "core/text_scan.h"
#include "test_resource.h"
#include "ui/document_tabs.h"
#include "ui/external_change_controller.h"
#include "ui/file_probe.h"
#include "ui/glib_timer.h"
#include "ui/save_controller.h"
#include "ui/tabs_external_host.h"

namespace read_back_test {

namespace fs = std::filesystem;
using vermilion::BannerKind;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::FileLook;
using vermilion::ScanResult;
using vermilion::ui::DocumentSaver;
using vermilion::ui::DocumentTabs;
using vermilion::ui::SaveController;

inline bool g_display = false;

// How long a quit waits here for a save that does not end, instead of the program's five seconds.
inline constexpr unsigned kShortLimitMs = 600;

inline bool pump_until(const std::function<bool()>& done) {
    const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

inline void write_file(const std::string& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << bytes;
}

inline std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream all;
    all << in.rdbuf();
    return all.str();
}

// The button `label` of the question that is open, or nullptr.
inline GtkWidget* button_in(GtkWidget* widget, const std::string& label) {
    if (GTK_IS_BUTTON(widget)) {
        const char* text = gtk_button_get_label(GTK_BUTTON(widget)); // borrowed
        if (text != nullptr && label == text) {
            return widget;
        }
    }
    for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        if (GtkWidget* found = button_in(child, label)) {
            return found;
        }
    }
    return nullptr;
}

inline GtkWidget* question_button(const std::string& label) {
    GListModel* windows = gtk_window_get_toplevels(); // borrowed
    for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
        auto* window = static_cast<GtkWidget*>(g_list_model_get_item(windows, i));
        GtkWidget* found = button_in(window, label);
        g_object_unref(window);
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

class ReadBackTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        gchar* made = g_dir_make_tmp("vermilion-read-back-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        ASSERT_TRUE(folder);
        folder_ = folder.get();
        g_setenv("XDG_CACHE_HOME", folder_.c_str(), TRUE);
        path_ = folder_ + "/a.txt";
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        tabs_ = std::make_unique<DocumentTabs>(
            list_,
            DocumentTabs::Callbacks{
                [this] {
                    const auto* page = tabs_ ? tabs_->editor(id_) : nullptr;
                    busy_when_told_.push_back(page != nullptr && page->busy());
                },
                [](DocumentId) {},
                [](const std::string&) {},
                [](const std::string&, const std::string&) {},
                [this](DocumentId id, DocumentSaver::Outcome outcome, const std::string& error) {
                    outcomes_.push_back(outcome);
                    saves_->on_saved(id, outcome, error);
                },
                [this](DocumentId id) {
                    if (external_) {
                        external_->settled(id);
                    }
                },
                {},
                [this](DocumentId id) { saves_->on_read_back_late(id); },
                [this](DocumentId id) {
                    if (external_) {
                        external_->check(id);
                    }
                }});
        SaveController::Callbacks callbacks;
        callbacks.changed = [] {};
        callbacks.message = [this](const std::string& text) { messages_.push_back(text); };
        callbacks.error = [this](const std::string& message, const std::string& detail) {
            errors_.push_back(message + "\n" + detail);
        };
        callbacks.look = [](DocumentId, const std::function<void(FileLook)>& done) {
            done(FileLook::Same);
        };
        callbacks.not_as_saved = [this](DocumentId id) {
            told_.push_back(id);
            if (external_) {
                external_->check(id);
            }
        };
        callbacks.show_diff = [this](DocumentId) { ++shown_; };
        saves_ = std::make_unique<SaveController>(parent_, list_, *tabs_, std::move(callbacks),
                                                  kShortLimitMs);
        write_file(path_, "one\n");
        open();
    }

    void TearDown() override {
        external_.reset();
        host_.reset();
        saves_.reset();
        tabs_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
        std::error_code error;
        fs::remove_all(folder_, error);
    }

    void open() {
        std::optional<ScanResult> found;
        vermilion::ui::FileProbe reading(
            path_,
            vermilion::ui::FileProbe::Callbacks{
                [](int) {},
                [&found](const vermilion::ui::FileProbe::Result& result) { found = result.scan; }});
        ASSERT_TRUE(pump_until([&found] { return found.has_value(); }));
        const std::optional<DocumentId> id = tabs_->add_file(path_, "a.txt", *found);
        ASSERT_TRUE(id.has_value());
        id_ = *id;
        ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->quiet(); }));
        GtkTextBuffer* buffer = GTK_TEXT_BUFFER(tabs_->editor(id_)->buffer());
        gtk_text_buffer_insert_at_cursor(buffer, "two\n", -1);
    }

    // `disk` runs on the worker thread when a save has written the file, before it is read back.
    void after_write(std::function<void()> disk) {
        tabs_->editor(id_)->set_saved_checker(
            [disk = std::move(disk)](const std::string& path, const std::string& text,
                                     const vermilion::TextFormat& format) {
                disk();
                return vermilion::check_saved_file(path, text, format);
            });
    }

    // The disk keeps something else than what is saved, every time; or what is saved.
    void keep_wrong() {
        after_write([path = path_] { write_file(path, "wrong\n"); });
    }
    void keep_right() {
        after_write([] {});
    }

    // The same as keep_wrong(), but the answer waits until `go_` is true.
    void keep_wrong_slowly() {
        after_write([path = path_, go = go_] {
            write_file(path, "wrong\n");
            while (!*go) {
                g_usleep(1000);
            }
        });
    }

    // The answer is right, but comes only once `go` is true; the save waits for it for limit_ms.
    void answer_slowly(unsigned limit_ms, std::shared_ptr<std::atomic<bool>> go) {
        tabs_->editor(id_)->set_saved_checker(
            [go = std::move(go)](const std::string& path, const std::string& text,
                                 const vermilion::TextFormat& format) {
                while (!*go) {
                    g_usleep(1000);
                }
                return vermilion::check_saved_file(path, text, format);
            },
            limit_ms);
    }

    // Saves the document to its own file and waits for the end: whether it counts as saved.
    bool save_and_wait() {
        std::optional<bool> saved;
        saves_->save(id_, [&saved](bool ok) { saved = ok; });
        EXPECT_TRUE(pump_until([&saved] { return saved.has_value(); }));
        return saved.value_or(false);
    }

    GtkTextBuffer* buffer() const { return GTK_TEXT_BUFFER(tabs_->editor(id_)->buffer()); }

    void spin(int ms) {
        const gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
        pump_until([end] { return g_get_monotonic_time() >= end; });
    }

    // The real controller and host, as the window has them.
    void watch() {
        settings_ = std::make_unique<vermilion::SettingsFile>(folder_ + "/settings.ini");
        host_ = std::make_unique<vermilion::ui::TabsExternalHost>(
            parent_, *tabs_, *settings_, [](const std::string&) {}, [](DocumentId) {},
            [this](DocumentId id) { saves_->save(id); });
        external_ = std::make_unique<vermilion::ui::ExternalChangeController>(
            list_, *host_, std::make_unique<vermilion::ui::GlibTimer>());
    }

    // Saves on a bad disk and waits for the bar.
    void save_wrong_with_the_bar() {
        watch();
        keep_wrong();
        saves_->save(id_);
        ASSERT_TRUE(pump_until([this] { return tabs_->editor(id_)->banner_visible(); }));
        EXPECT_EQ(tabs_->editor(id_)->banner_text(),
                  vermilion::banner_text(BannerKind::NotAsSaved, "a.txt"));
    }

    // Presses `label` in the question once it is open.
    void press(const std::string& label) {
        ASSERT_TRUE(pump_until([&label] { return question_button(label) != nullptr; })) << label;
        g_signal_emit_by_name(question_button(label), "clicked");
        // The question's window goes from the main loop: before the test's own window does.
        EXPECT_TRUE(pump_until([&label] { return question_button(label) == nullptr; })) << label;
    }

    void expect_text_kept() {
        ASSERT_NE(tabs_->editor(id_), nullptr);
        EXPECT_EQ(tabs_->editor(id_)->text(), "two\none\n");
        EXPECT_TRUE(list_.find(id_)->modified);
        EXPECT_EQ(told_, std::vector<DocumentId>{id_});
        EXPECT_EQ(messages_.back(), vermilion::banner_text(BannerKind::NotAsSaved, "a.txt"));
    }

    std::string folder_;
    std::string path_;
    GtkWindow* parent_ = nullptr;
    DocumentList list_;
    std::unique_ptr<DocumentTabs> tabs_;    // after list_, which it uses
    std::unique_ptr<SaveController> saves_; // after tabs_, which it uses
    std::unique_ptr<vermilion::SettingsFile> settings_;
    std::unique_ptr<vermilion::ui::TabsExternalHost> host_;
    std::unique_ptr<vermilion::ui::ExternalChangeController> external_;
    std::shared_ptr<std::atomic<bool>> go_ = std::make_shared<std::atomic<bool>>(false);
    std::vector<std::string> messages_;
    std::vector<std::string> errors_; // each: the message, a line end and the detail
    std::vector<DocumentSaver::Outcome> outcomes_;
    std::vector<DocumentId> told_;
    std::vector<bool> busy_when_told_; // whether the page was busy, each time the window was told
    int shown_ = 0;                    // how often a question's Show Diff was pressed
    DocumentId id_ = 0;
};

} // namespace read_back_test
