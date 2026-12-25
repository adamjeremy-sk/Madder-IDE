// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs saves and the questions around them; their endings are handled from the main loop.

#include "ui/save_controller.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>

#include "core/external_messages.h"
#include "core/save_messages.h"
#include "core/translate.h"
#include "ui/close_dialog.h"
#include "ui/editor_page.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

constexpr int kSave = 0;
constexpr int kCloseWithoutSaving = 1;

void report(const std::function<void(bool)>& done, bool saved) {
    if (done) {
        done(saved);
    }
}

} // namespace

// Full reference from _new (not floating).
SaveController::SaveController(GtkWindow* parent, DocumentList& list, DocumentTabs& tabs,
                               Callbacks callbacks, unsigned look_limit_ms)
    : parent_(parent), list_(list), tabs_(tabs), callbacks_(std::move(callbacks)),
      cancellable_(gtkx::ObjectPtr<GCancellable>::adopt(g_cancellable_new())),
      look_limit_ms_(look_limit_ms), look_limit_(callbacks_.look, look_limit_ms) {}

SaveController::~SaveController() {
    g_cancellable_cancel(cancellable_.get());
}

void SaveController::save(DocumentId id, std::function<void(bool)> done) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr || record->read_only) {
        report(done, false);
        return;
    }
    if (record->path.empty()) {
        save_as(id, std::move(done));
        return;
    }
    const std::size_t places = undecided(id);
    if (places > 0) {
        ask_undecided(id, places, std::move(done));
        return;
    }
    start(id, record->path, false, std::move(done));
}

// Full references from _new (not floating); save() keeps its own while the dialog is shown. Only
// one Save As dialog is open at a time.
void SaveController::save_as(DocumentId id, std::function<void(bool)> done) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr || record->read_only || choosing_ != 0) {
        report(done, false);
        return;
    }
    auto dialog = gtkx::ObjectPtr<GtkFileDialog>::adopt(gtk_file_dialog_new());
    gtk_file_dialog_set_title(dialog.get(), tr("Save As"));
    gtk_file_dialog_set_modal(dialog.get(), TRUE);
    if (record->path.empty()) {
        // An untitled document is offered in the home folder. g_get_home_dir() is borrowed.
        auto home = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(g_get_home_dir()));
        gtk_file_dialog_set_initial_folder(dialog.get(), home.get());
        gtk_file_dialog_set_initial_name(dialog.get(), record->title.c_str());
    } else {
        auto file = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(record->path.c_str()));
        gtk_file_dialog_set_initial_file(dialog.get(), file.get());
    }
    choosing_ = id;
    choosing_done_ = std::move(done);
    gtk_file_dialog_save(dialog.get(), parent_, cancellable_.get(), &SaveController::on_chosen,
                         guard_.ticket());
}

// A dismissed dialog, or a location without a local path, cancels the save (and so a close or
// quit that waits for it).
void SaveController::on_chosen(GObject* source, GAsyncResult* result, gpointer ticket) {
    GError* raw = nullptr;
    auto file = gtkx::ObjectPtr<GFile>::adopt(
        gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, &raw));
    std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
    SaveController* self = gtkx::AsyncGuard<SaveController>::take(ticket);
    if (self == nullptr) {
        return;
    }
    DocumentId id = self->choosing_;
    std::function<void(bool)> done = std::move(self->choosing_done_);
    self->choosing_ = 0;
    self->choosing_done_ = nullptr;
    std::string path = file ? gtkx::take_string(g_file_get_path(file.get())) : std::string();
    if (path.empty()) {
        report(done, false);
        return;
    }
    self->save_to(id, path, std::move(done));
}

void SaveController::request_close(DocumentId id) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id);
    if (record == nullptr || editor == nullptr) {
        return;
    }
    if (pending_.count(id) != 0) {
        close_after_save_.insert(id);
        callbacks_.message(busy_message(record->title));
        return;
    }
    if (editor->saving()) {
        callbacks_.message(busy_message(record->title));
        return;
    }
    if (!closing_.insert(id).second) {
        return; // the look for this tab is already under way
    }
    look_at(id,
            [this, id](FileLook look) { defer([this, id, look] { continue_close(id, look); }); });
}

// The look ended (from the main loop): the question, worded for what the look found.
void SaveController::continue_close(DocumentId id, FileLook look) {
    closing_.erase(id);
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id);
    if (record == nullptr || editor == nullptr) {
        return;
    }
    if (pending_.count(id) != 0) {
        close_after_save_.insert(id);
        callbacks_.message(busy_message(record->title));
        return;
    }
    if (editor->saving()) {
        callbacks_.message(busy_message(record->title));
        return;
    }
    if (!record->needs_save()) {
        tabs_.close(id);
        return;
    }
    OpenQuestion question = close_question_for(
        record->title, close_case(record->modified, record->deleted_on_disk, look), undecided(id));
    ask(parent_, question.message, question.detail,
        {tr("Save"), tr("Close Without Saving"), tr("Cancel")}, [this, id](int button) {
            if (button == kSave) {
                save_decided(id, [this, id](bool saved) {
                    if (saved) {
                        tabs_.close(id);
                    }
                });
            } else if (button == kCloseWithoutSaving) {
                tabs_.close(id);
            }
        });
}

void SaveController::ask_before_quit(std::function<void()> quit) {
    if (quitting_ && (quit_saving_ == 0 || pending_.count(quit_saving_) == 0)) {
        return;
    }
    quitting_ = true;
    ++quit_round_;
    quit_saving_ = 0;
    quit_waited_ = false;
    quit_skipped_.clear();
    quit_looks_.clear();
    quit_ = std::move(quit);
    std::vector<DocumentId> ids;
    for (const DocumentRecord& record : list_.records()) {
        ids.push_back(record.id);
    }
    quit_waiting_ = ids.size();
    if (ids.empty()) {
        next_quit_question();
        return;
    }
    for (DocumentId id : ids) {
        look_at(id, [this, id](FileLook look) { quit_looked(id, look); });
    }
}

// One look at quit answered; when every look has, the questions start from the main loop.
void SaveController::quit_looked(DocumentId id, FileLook look) {
    quit_looks_[id] = look;
    if (quit_waiting_ > 0) {
        --quit_waiting_;
    }
    if (quit_waiting_ == 0) {
        defer([this] { next_quit_question(); });
    }
}

// Without a look to ask, or when the look takes longer than its limit, the answer is Unknown,
// so the usual question is asked.
void SaveController::look_at(DocumentId id, std::function<void(FileLook)> done) {
    look_limit_.start(id, std::move(done));
}

// While "Save Anyway?" is open the wait has no end: the person is answering.
void SaveController::wait_for_saves() {
    quit_after_saves_ = true; // go_on_after_save() comes back to the questions
    if (save_anyway_open_ > 0) {
        return;
    }
    save_wait_.start(look_limit_ms_, [this] {
        quit_after_saves_ = false;
        quit_waited_ = true;
        next_quit_question();
    });
}

// The quit itself is deferred: it destroys the window, and with it this object.
void SaveController::next_quit_question() {
    // The save of a tab that was closed meanwhile never ends here.
    for (auto it = pending_.begin(); it != pending_.end();) {
        it = list_.find(it->first) == nullptr ? pending_.erase(it) : std::next(it);
    }
    if ((!pending_.empty() && !quit_waited_) || save_anyway_open_ > 0) {
        wait_for_saves();
        return;
    }
    std::vector<DocumentId> ids;
    for (const DocumentRecord& record : list_.records()) {
        if (record.needs_save() || pending_.count(record.id) != 0) {
            ids.push_back(record.id);
        }
    }
    auto next = std::find_if(ids.begin(), ids.end(), [this](DocumentId id) {
        return std::find(quit_skipped_.begin(), quit_skipped_.end(), id) == quit_skipped_.end();
    });
    if (next == ids.end()) {
        quitting_ = false;
        quit_looks_.clear();
        defer(std::move(quit_));
        quit_ = nullptr;
        return;
    }
    DocumentId id = *next;
    tabs_.select(id);
    const DocumentRecord* record = list_.find(id);
    auto looked = quit_looks_.find(id);
    const FileLook look = looked != quit_looks_.end() ? looked->second : FileLook::Unknown;
    OpenQuestion question = close_question_for(
        record->title, close_case(record->modified, record->deleted_on_disk, look), undecided(id));
    quit_asking_ = true;
    ask(parent_, question.message, question.detail,
        {tr("Save"), tr("Close Without Saving"), tr("Cancel")}, [this, id](int button) {
            quit_asking_ = false;
            if (button == kSave) {
                quit_saving_ = id;
                save_decided(id, [this, round = quit_round_](bool saved) {
                    if (round != quit_round_) {
                        return; // the quit has begun again since
                    }
                    quit_saving_ = 0;
                    if (saved) {
                        next_quit_question();
                    } else {
                        quitting_ = false;
                    }
                });
            } else if (button == kCloseWithoutSaving) {
                quit_skipped_.push_back(id);
                next_quit_question();
            } else {
                quitting_ = false;
            }
        });
}

// Runs inside the saver's callback chain (EditorPage, DocumentTabs): the ending is handled from
// the main loop, where closing the tab or the window is safe.
void SaveController::on_saved(DocumentId id, DocumentSaver::Outcome outcome,
                              const std::string& error) {
    defer([this, id, outcome, error] { finish(id, outcome, error); });
}

void SaveController::start(DocumentId id, const std::string& path, bool overwrite_changes,
                           std::function<void(bool)> done) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id);
    if (record == nullptr || editor == nullptr) {
        report(done, false);
        return;
    }
    // A save that has ended in the page still has its ending here to come (finish()).
    if (editor->busy() || pending_.count(id) != 0) {
        callbacks_.message(busy_message(record->title));
        report(done, false);
        return;
    }
    pending_[id] = Pending{path, record->format, std::move(done)};
    editor->save(path, record->format, overwrite_changes);
    callbacks_.changed();
}

void SaveController::finish(DocumentId id, DocumentSaver::Outcome outcome,
                            const std::string& error) {
    auto it = pending_.find(id);
    if (it == pending_.end()) {
        return;
    }
    Pending pending = std::move(it->second);
    pending_.erase(it);
    const DocumentRecord* record = list_.find(id);
    callbacks_.changed();
    if (record == nullptr) {
        report(pending.done, false);
        go_on_after_save(id, true); // its tab is closed
        return;
    }
    if (outcome == DocumentSaver::Outcome::ChangedOnDisk) {
        ask_save_anyway(id, pending);
        return;
    }
    if (outcome == DocumentSaver::Outcome::Failed) {
        OpenQuestion problem = save_error(record->title, error);
        callbacks_.message(problem.message + ".");
        callbacks_.error(problem.message, problem.detail);
        report(pending.done, false);
        go_on_after_save(id, false);
        return;
    }
    finish_written(id, outcome, pending);
}

// The file changed since the document was opened. One question at a time: with a question at quit
// open the save is given up, and the document keeps what it has.
void SaveController::ask_save_anyway(DocumentId id, const Pending& pending) {
    const OpenQuestion question = changed_on_disk_question(list_.find(id)->title);
    if (quit_asking_) {
        callbacks_.message(question.message);
        report(pending.done, false);
        go_on_after_save(id, false);
        return;
    }
    ++save_anyway_open_;
    save_wait_.stop();
    ask(parent_, question.message, question.detail, {tr("Save Anyway"), tr("Cancel")},
        [this, id, pending](int button) {
            --save_anyway_open_;
            if (button == 0) {
                start(id, pending.path, true, pending.done);
            } else {
                report(pending.done, false);
            }
            if (pending_.count(id) == 0) {
                go_on_after_save(id, false); // nothing is being saved
            } else if (quit_after_saves_) {
                wait_for_saves();
            }
        });
}

// The file is written. The document is the file's from now on also when that holds something else:
// Save Again then goes to it.
void SaveController::finish_written(DocumentId id, DocumentSaver::Outcome outcome,
                                    const Pending& pending) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id); // borrowed
    if (record == nullptr || editor == nullptr) {
        report(pending.done, false);
        return;
    }
    const bool new_file = pending.path != record->path;
    if (new_file) {
        list_.set_path(id, pending.path,
                       gtkx::take_string(g_filename_display_basename(pending.path.c_str())));
        editor->guess_language(pending.path);
    }
    // Written with one line ending; the format itself may have been chosen anew since.
    list_.set_format(id, record->format, false);
    // The buffer's own flag: the text may have changed since the save ended.
    const bool modified = gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(editor->buffer())) != FALSE;
    list_.set_modified(id, modified);
    tabs_.refresh_tab(id);
    // By now a late answer may have come, so the page tells, not the outcome.
    const bool saved = outcome == DocumentSaver::Outcome::Saved ||
                       editor->read_back() == EditorPage::ReadBack::Same;
    if (saved) {
        editor->hide_banner(); // whatever it said was about the file before
        callbacks_.message(saved_message(list_.find(id)->title));
    }
    if (new_file && callbacks_.named) {
        callbacks_.named(pending.path);
    }
    callbacks_.changed();
    if (!saved) {
        tell_read_back(id);
    }
    report(pending.done, saved && !modified);
    go_on_after_save(id, saved);
}

void SaveController::on_read_back_late(DocumentId id) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id); // borrowed
    if (record == nullptr || editor == nullptr || pending_.count(id) != 0) {
        return; // finish_written() is still to come
    }
    if (editor->read_back() == EditorPage::ReadBack::Same) {
        editor->hide_banner();
        callbacks_.message(saved_message(record->title));
    } else {
        tell_read_back(id);
    }
}

// Why the save of a document whose file is written does not count.
void SaveController::tell_read_back(DocumentId id) {
    const std::string title = list_.find(id)->title;
    if (tabs_.editor(id)->read_back() != EditorPage::ReadBack::Differs) {
        callbacks_.message(not_read_back_message(title));
        return;
    }
    callbacks_.message(banner_text(BannerKind::NotAsSaved, title));
    if (callbacks_.not_as_saved) {
        callbacks_.not_as_saved(id);
    }
}

// A close or a quit that was asked for while the document saved goes on after a save that went
// well, and is given up after any other, as after a save that the question at a close started.
void SaveController::go_on_after_save(DocumentId id, bool well) {
    if (close_after_save_.erase(id) != 0 && well) {
        defer([this, id] { request_close(id); });
    }
    if (!quit_after_saves_ || (well && (!pending_.empty() || save_anyway_open_ > 0))) {
        return;
    }
    quit_after_saves_ = false;
    save_wait_.stop();
    if (well) {
        defer([this] { next_quit_question(); });
    } else {
        quitting_ = false;
    }
}

// One deferred task per main-loop pass; the next pass is booked before the task runs, because a
// task may destroy this object (the guard then turns the booked pass into nothing).
void SaveController::defer(std::function<void()> work) {
    deferred_.push_back(std::move(work));
    if (!idle_pending_) {
        idle_pending_ = true;
        g_idle_add_once(&SaveController::run_deferred, guard_.ticket());
    }
}

void SaveController::run_deferred(gpointer ticket) {
    SaveController* self = gtkx::AsyncGuard<SaveController>::take(ticket);
    if (self == nullptr) {
        return;
    }
    self->idle_pending_ = false;
    if (self->deferred_.empty()) {
        return;
    }
    std::function<void()> work = std::move(self->deferred_.front());
    self->deferred_.erase(self->deferred_.begin());
    if (!self->deferred_.empty()) {
        self->idle_pending_ = true;
        g_idle_add_once(&SaveController::run_deferred, self->guard_.ticket());
    }
    work();
}

} // namespace vermilion::ui
