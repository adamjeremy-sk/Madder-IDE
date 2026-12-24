// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs the open dialog, checks the chosen file with a FileProbe and asks before odd files open.

#include "ui/file_opener.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/open_arguments.h"
#include "core/open_messages.h"
#include "core/open_queue.h"
#include "core/recent_files.h"
#include "ui/close_dialog.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

// Full reference from _new (not floating).
FileOpener::FileOpener(GtkWindow* parent, Callbacks callbacks)
    : parent_(parent), callbacks_(std::move(callbacks)),
      cancellable_(gtkx::ObjectPtr<GCancellable>::adopt(g_cancellable_new())) {}

FileOpener::~FileOpener() {
    g_cancellable_cancel(cancellable_.get());
}

// Full reference from _new (not floating); open() keeps its own while the dialog is shown.
void FileOpener::choose() {
    auto dialog = gtkx::ObjectPtr<GtkFileDialog>::adopt(gtk_file_dialog_new());
    gtk_file_dialog_set_title(dialog.get(), "Open");
    gtk_file_dialog_set_modal(dialog.get(), TRUE);
    // The dialog starts in the home folder, not in "Recent". g_get_home_dir() is borrowed.
    auto home = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(g_get_home_dir()));
    gtk_file_dialog_set_initial_folder(dialog.get(), home.get());
    gtk_file_dialog_open(dialog.get(), parent_, cancellable_.get(), &FileOpener::on_chosen,
                         guard_.ticket());
}

// A dismissed dialog (Cancel, Escape) is not an error. A location without a local path (a
// remote location) cannot be opened yet.
void FileOpener::on_chosen(GObject* source, GAsyncResult* result, gpointer ticket) {
    GError* raw = nullptr;
    auto file = gtkx::ObjectPtr<GFile>::adopt(
        gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, &raw));
    std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
    FileOpener* self = gtkx::AsyncGuard<FileOpener>::take(ticket);
    if (self == nullptr || !file) {
        return;
    }
    std::string path = gtkx::take_string(g_file_get_path(file.get()));
    if (path.empty()) {
        std::string name = gtkx::take_string(g_file_get_parse_name(file.get()));
        self->callbacks_.error("Could not open " + quoted(name),
                               "Only files on this computer can be opened.");
        return;
    }
    self->open_path(path);
}

void FileOpener::open_batch(OpenBatch batch) {
    queue_.push(std::move(batch));
    idle_told_ = false;
    pump();
}

void FileOpener::open_paths(const std::vector<std::string>& paths, bool remember) {
    OpenBatch batch;
    batch.paths = paths;
    batch.remember = remember;
    open_batch(std::move(batch));
}

void FileOpener::open_path(const std::string& path) {
    open_paths({path});
}

void FileOpener::set_waits(unsigned order_ms, unsigned silent_ms) {
    order_wait_ms_ = order_ms;
    silent_ms_ = silent_ms;
}

const OpenBatch* FileOpener::late() const {
    return turn_ && turn_->late ? turn_->batch.get() : nullptr;
}

bool FileOpener::is_open(const std::string& path) const {
    return callbacks_.is_open && callbacks_.is_open(path);
}

// A file that has a tab needs no look, so a tab whose share has gone silent is still selected at
// once.
void FileOpener::start_looks() {
    while (std::optional<OpenQueue::Look> look = queue_.next_look(g_get_monotonic_time())) {
        if (is_open(look->path)) {
            queue_.looked(look->ticket, std::nullopt);
            continue;
        }
        looks_.run<PathLook>(
            [path = look->path, looker = looker_](const CancelCheck&) { return looker(path); },
            [this, ticket = look->ticket](PathLook answer) {
                queue_.looked(ticket, std::move(answer));
                pump();
            },
            BackgroundPriority::Own);
    }
}

void FileOpener::pump() {
    start_looks();
    if (queue_.busy()) {
        set_timers();
        return;
    }
    while (std::optional<OpenTurn> turn = queue_.next()) {
        turn_ = std::move(turn);
        idle_told_ = false;
        if (start()) {
            set_timers();
            return;
        }
        turn_.reset();
        queue_.finished();
    }
    set_timers();
    if (queue_.idle() && !idle_told_) {
        idle_told_ = true;
        if (callbacks_.idle) {
            callbacks_.idle();
        }
    }
}

void FileOpener::set_timers() {
    if (!queue_.held_back()) {
        order_wait_.stop();
    } else if (!order_wait_.pending()) {
        order_wait_.start(order_wait_ms_, [this] {
            queue_.go_past();
            pump();
        });
    }
    const std::optional<std::int64_t> oldest = queue_.oldest_look_us();
    if (!oldest) {
        silent_.stop();
    } else if (!silent_.pending()) {
        const std::int64_t past_ms = (g_get_monotonic_time() - *oldest) / 1000;
        const std::int64_t left = static_cast<std::int64_t>(silent_ms_) - past_ms;
        silent_.start(left > 0 ? static_cast<unsigned>(left) : 0, [this] { on_silent(); });
    }
}

void FileOpener::on_silent() {
    const std::int64_t limit_us = static_cast<std::int64_t>(silent_ms_) * 1000;
    const std::vector<std::string> silent = queue_.overdue(g_get_monotonic_time(), limit_us);
    if (silent.empty()) { // the answer came first, and a younger look runs
        set_timers();
        return;
    }
    pump();
    callbacks_.message(waiting_message(silent));
}

bool FileOpener::start() {
    const std::string path = turn_->path;
    if (turn_->late ? is_open(path) : callbacks_.select_if_open(path)) {
        return false;
    }
    if (turn_->look) {
        return on_looked(path, *turn_->look);
    }
    // Its tab was closed since.
    looks_.run<PathLook>([path, looker = looker_](const CancelCheck&) { return looker(path); },
                         [this, path](PathLook look) {
                             if (!on_looked(path, look)) {
                                 file_done();
                             }
                         },
                         BackgroundPriority::Own);
    return true;
}

// A file inside an encrypted project goes before anything else, a file over the limit is asked
// about before its check reads it, and a file that could not be measured goes to its check, which
// reports why.
bool FileOpener::on_looked(const std::string& path, const PathLook& look) {
    std::string title = gtkx::take_string(g_filename_display_basename(path.c_str()));
    if (look.place) {
        if (callbacks_.encrypted) {
            callbacks_.encrypted(path, title, *look.place);
        }
        return false;
    }
    if (look.kind != PathKind::File) {
        if (turn_->batch->refused) {
            turn_->batch->refused(path, look.kind);
            return false;
        }
        callbacks_.message("Could not open " + quoted(title) + ".");
        callbacks_.error("Could not open " + quoted(title), recent_gone_message(path, look.kind));
        return false;
    }
    if (look.size && over_large_file_limit(*look.size, large_file_limit_)) {
        OpenQuestion question = large_file_question(title, *look.size);
        callbacks_.message(question.message);
        put_question(question, [this, path, title](int answer) {
            if (answer == 0) {
                begin_check(path, title);
            } else {
                file_done();
            }
        });
        return true;
    }
    begin_check(path, title);
    return true;
}

void FileOpener::begin_check(const std::string& path, const std::string& title) {
    check_started_us_ = g_get_monotonic_time();
    probe_ = std::make_unique<FileProbe>(
        path, FileProbe::Callbacks{[this, title](int percent) {
                                       callbacks_.message(checking_message(title, percent));
                                   },
                                   [this, path, title](const FileProbe::Result& result) {
                                       on_checked(path, title, result);
                                   }});
}

void FileOpener::put_question(const OpenQuestion& question, std::function<void(int)> on_answer) {
    const std::vector<std::string> buttons{"Open Anyway", "Cancel"};
    if (asker_) {
        asker_(question.message, question.detail, buttons, std::move(on_answer));
        return;
    }
    ask(parent_, question.message, question.detail, buttons, std::move(on_answer));
}

void FileOpener::file_done() {
    turn_.reset();
    queue_.finished();
    pump();
}

// Runs from the probe's own callback; resetting probe_ destroys it, which is allowed there, so the
// arguments are copied first.
void FileOpener::on_checked(const std::string& path, const std::string& title,
                            const FileProbe::Result& result) {
    check_us_ = g_get_monotonic_time() - check_started_us_;
    std::string file_path = path;
    std::string file_title = title;
    FileProbe::Result checked = result;
    probe_.reset();
    if (!checked.ok) {
        callbacks_.message("Could not open " + quoted(file_title) + ".");
        callbacks_.error("Could not open " + quoted(file_title), checked.error);
        file_done();
        return;
    }
    OpenWarning warning = open_warning(checked.scan, long_line_limit_);
    if (warning == OpenWarning::None) {
        callbacks_.open(file_path, file_title, checked.scan, turn_->batch->remember);
        file_done();
        return;
    }
    OpenQuestion question = open_question(file_title, warning, checked.scan.longest_line);
    callbacks_.message(question.message);
    put_question(question, [this, file_path, file_title, scan = checked.scan,
                            remember = turn_->batch->remember](int answer) {
        if (answer == 0) {
            callbacks_.open(file_path, file_title, scan, remember);
        }
        file_done();
    });
}

} // namespace vermilion::ui
