// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The main window's start and its tabs of the last quit: reopened at a plain start, kept at a quit,
// where the program's rules allow it (core/editor_program.h: the light editor does, the IDE never).

#include <optional>
#include <string>
#include <vector>

#include "core/editor_program.h"
#include "core/editor_settings.h"
#include "core/last_tabs.h"
#include "core/log.h"
#include "core/open_arguments.h"
#include "core/recovery_store.h"
#include "core/reopen_plan.h"
#include "core/start_choice.h"
#include "ui/main_window.h"

namespace vermilion::ui {

namespace {

// The group of state.ini that holds the tabs of `program`: the name of its recovery folder.
const char* tabs_group(RecoveryProgram program) {
    return recovery_program_name(program);
}

} // namespace

void MainWindow::start(bool plain) {
    if (started_) {
        return;
    }
    started_ = true;
    reopen_on_start_ = reopens_last_tabs(program_, load_settings(settings_).start_choice, plain);
    offer_recovery();
}

void MainWindow::on_recovery_ended() {
    if (!reopen_on_start_) {
        return;
    }
    reopen_on_start_ = false;
    reopen_last_tabs();
}

// The files open through the command line's way in: the blank page, a file already open, the line
// about the skipped files. They do not go on the recent list: they were open, not opened now.
void MainWindow::reopen_last_tabs() {
    SettingsFile state(default_state_path());
    state.load();
    const ReopenPlan plan = plan_reopen(load_last_tabs(state, tabs_group(program_)), classify_path);
    reopen_active_ = plan.active;
    std::vector<std::string> messages;
    const std::string text = reopen_message(plan);
    if (!text.empty()) {
        messages.push_back(text);
    }
    open_command_line(plan.paths, messages, false);
}

std::vector<DocumentId> MainWindow::tab_order() const {
    std::vector<DocumentId> order;
    for (const DocumentRecord& record : list_.records()) {
        order.push_back(record.id);
    }
    return order;
}

// A failed write is only logged because the window is closing. A program that keeps no tabs
// writes nothing, so its group of state.ini stays as it was.
void MainWindow::remember_tabs(const std::vector<DocumentId>& order,
                               std::optional<DocumentId> active) {
    if (!keeps_last_tabs(program_)) {
        return;
    }
    SettingsFile state(default_state_path());
    state.load();
    store_last_tabs(collect_last_tabs(order, active, list_), state, tabs_group(program_));
    const Status saved = state.save();
    if (!saved.is_ok()) {
        logging::warning("state: the tabs were not kept: " + saved.error().message);
    }
}

} // namespace vermilion::ui
