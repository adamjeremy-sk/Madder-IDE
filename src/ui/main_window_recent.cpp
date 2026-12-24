// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The main window's File > Open Recent: the list read from state.ini, its entries and Clear Recent.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/batch_place.h"
#include "core/last_tabs.h"
#include "core/log.h"
#include "core/open_arguments.h"
#include "core/open_queue.h"
#include "core/recent_files.h"
#include "core/recovery_store.h"
#include "ui/main_window.h"

namespace vermilion::ui {

namespace {

// The group of state.ini that holds the recent files of `program`: its recovery folder, the
// same group that holds its tabs.
const char* recent_group(RecoveryProgram program) {
    return recovery_program_name(program);
}

// True while the keyboard focus is in a menu: the window's focus widget has a popover ancestor
// (the menu bar's and the status bar's menus are popovers).
bool focus_in_menu(GtkWindow* window) {
    GtkWidget* focus = gtk_root_get_focus(GTK_ROOT(window)); // borrowed
    return focus != nullptr && gtk_widget_get_ancestor(focus, GTK_TYPE_POPOVER) != nullptr;
}

} // namespace

void MainWindow::start_recent() {
    auto on_focus = [this](GObject*, GParamSpec*) {
        if (recent_due_) {
            show_recent();
        }
    };
    recent_focus_ =
        gtkx::connect<void(GObject*, GParamSpec*)>(window_, "notify::focus-widget", on_focus);
    SettingsFile state(default_state_path());
    state.load();
    recent_ = load_recent(state, recent_group(program_));
    show_recent();
}

void MainWindow::show_recent() {
    if (focus_in_menu(window_)) {
        recent_due_ = true;
        return;
    }
    recent_due_ = false;
    recent_menu_.show(recent_entries(recent_));
    set_enabled("clear-recent", !recent_.empty());
}

std::string MainWindow::keep_recent() {
    show_recent();
    SettingsFile state(default_state_path());
    state.load();
    store_recent(recent_, state, recent_group(program_));
    const Status saved = state.save();
    if (saved.is_ok()) {
        return {};
    }
    logging::warning("state: the recent files were not kept: " + saved.error().message);
    if (recent_write_failed_) {
        return {};
    }
    recent_write_failed_ = true;
    return recent_write_failed_message(saved.error().message);
}

// An open tab is looked for before the disk, as File > Open does, so the tab of a file that is
// gone is still selected and its entry stays.
void MainWindow::open_recent(const std::string& uri) {
    const std::optional<std::string> path = recent_path(uri);
    if (!path) {
        return;
    }
    const DocumentRecord* open = list_.find_by_path(*path);
    if (open != nullptr) {
        tabs_.select(open->id);
        return;
    }
    OpenBatch batch;
    batch.paths = {*path};
    batch.refused = [this](const std::string& gone, PathKind kind) { forget_recent(gone, kind); };
    opener_.open_batch(std::move(batch));
}

void MainWindow::forget_recent(const std::string& path, PathKind kind) {
    std::string message = recent_gone_message(path, kind);
    if (recent_.remove(path)) {
        const std::string failed = keep_recent();
        if (!failed.empty()) {
            message += "; " + failed;
        }
    }
    status_.show_message(message);
}

void MainWindow::add_recent(const std::string& path) {
    if (!recent_.add(path)) {
        return;
    }
    const std::string failed = keep_recent();
    if (!failed.empty()) {
        status_.show_message(failed);
    }
}

void MainWindow::open_checked_file(const std::string& path, const std::string& title,
                                   const ScanResult& scan, bool remember) {
    open_report_.checked(title, opener_.check_us());
    before_file_opens();
    std::optional<std::size_t> behind;
    if (const OpenBatch* batch = opener_.late()) {
        std::vector<std::string> tabs;
        for (const DocumentRecord& record : list_.records()) {
            tabs.push_back(record.path);
        }
        behind = batch_place(tabs, batch->paths, path);
    }
    const std::optional<DocumentId> id = tabs_.add_file(path, title, scan, behind);
    if (id && remember) {
        recent_waiting_.push_back(*id);
    }
}

void MainWindow::file_opened(DocumentId id) {
    const DocumentRecord* opened = list_.find(id); // borrowed
    const EditorPage* page = tabs_.editor(id);     // borrowed
    if (opened != nullptr && page != nullptr) {
        open_report_.opened(opened->title, page->status().language, page->load_times());
    }
    auto waiting = std::find(recent_waiting_.begin(), recent_waiting_.end(), id);
    if (waiting == recent_waiting_.end()) {
        return;
    }
    recent_waiting_.erase(waiting);
    const DocumentRecord* record = list_.find(id); // borrowed
    if (record != nullptr && !record->path.empty()) {
        add_recent(record->path);
    }
}

void MainWindow::clear_recent() {
    if (!recent_.clear()) {
        return;
    }
    const std::string failed = keep_recent();
    if (!failed.empty()) {
        status_.show_message(failed);
    }
}

} // namespace vermilion::ui
