// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The main window's start and its tabs of the last quit: reopened at a plain start, kept at a quit,
// where the program's rules allow it (core/editor_program.h: the light editor does, the IDE never).

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/editor_program.h"
#include "core/editor_settings.h"
#include "core/last_tabs.h"
#include "core/log.h"
#include "core/open_arguments.h"
#include "core/open_queue.h"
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

// The files do not go on the recent list: they were open, not opened now. One that is gone is told
// of on the status bar once the others are open (end_reopen).
void MainWindow::reopen_last_tabs() {
    SettingsFile state(default_state_path());
    state.load();
    reopen_ = plan_reopen(load_last_tabs(state, tabs_group(program_)));
    OpenBatch batch;
    batch.paths = reopen_->paths;
    batch.remember = false;
    batch.kept = true;
    batch.refused = [this](const std::string& path, PathKind kind) {
        if (reopen_) {
            not_reopened(*reopen_, path, kind);
        }
    };
    close_blank_on_open_ = true;
    opener_.open_batch(std::move(batch));
}

// Runs at the opener's idle: when the files are open, and again for each one that came late. The
// one that was active is selected, also when it comes late, if the person has done nothing since
// (tab_to_select); any other one opens behind. The person has been in none of these tabs, so
// Rearview Diff has no last tab yet.
void MainWindow::end_reopen() {
    if (!reopen_) {
        return;
    }
    const std::string text = reopen_message(*reopen_);
    reopen_->messages.clear();
    reopen_->over_limit = 0;
    if (!text.empty()) {
        add_pending_message(text);
    }
    std::vector<std::string> waiting;
    for (const OpenQueue::Kept& kept : opener_.kept_waiting()) {
        waiting.push_back(kept.path);
    }
    if (const std::optional<DocumentId> chosen = tab_to_select(*reopen_, list_, waiting)) {
        tabs_.select(*chosen);
        tab_history_.forget_others();
        update_quick_compare();
    }
    if (waiting.empty()) {
        reopen_.reset();
    }
}

std::vector<DocumentId> MainWindow::tab_order() const {
    std::vector<DocumentId> order;
    for (const DocumentRecord& record : list_.records()) {
        order.push_back(record.id);
    }
    return order;
}

MainWindow::QuitTabs MainWindow::tabs_at_quit() const {
    QuitTabs quit;
    quit.order = tab_order();
    quit.active = list_.active();
    if (reopen_) {
        quit.not_come = active_not_come(*reopen_, list_);
    }
    return quit;
}

// A tab that has not come back yet, since its share does not answer, stays on the list for the next
// start (LB-31), and so do all of them when the window closes before they were reopened (a quit
// while the Compare window shows a recovery copy). A failed write is only logged because the window
// is closing. A program that keeps no tabs writes nothing, so its group of state.ini stays as it
// was.
void MainWindow::remember_tabs(const QuitTabs& quit) {
    if (!keeps_last_tabs(program_)) {
        return;
    }
    SettingsFile state(default_state_path());
    state.load();
    LastTabs tabs = collect_last_tabs(order_at_quit(quit.order, tab_order()), quit.active, list_);
    for (const OpenQueue::Kept& waiting : opener_.kept_waiting()) {
        keep_waiting_tab(tabs, waiting.batch->paths, waiting.path);
    }
    if (quit.not_come) {
        make_active(tabs, *quit.not_come);
    }
    if (reopen_on_start_) {
        tabs = after_stored_tabs(load_last_tabs(state, tabs_group(program_)), tabs);
    }
    store_last_tabs(tabs, state, tabs_group(program_));
    const Status saved = state.save();
    if (!saved.is_ok()) {
        logging::warning("state: the tabs were not kept: " + saved.error().message);
    }
}

} // namespace vermilion::ui
