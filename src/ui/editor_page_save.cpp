// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The saves of a document's page: the check of the file before, the save, and the file read back.

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

#include "core/file_hash.h"
#include "core/file_rewrite.h"
#include "core/save_messages.h"
#include "ui/editor_page.h"
#include "ui/file_inspector.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

// Where a link leads is looked up on a thread of its own, because a network share may never answer.
// It comes first: whatever another program writes until it has answered is seen by the check.
void EditorPage::save(const std::string& path, const TextFormat& format, bool overwrite_changes) {
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view_), FALSE);
    modified_before_save_ = gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(buffer_)) != FALSE;
    edited_while_writing_ = false;
    checking_ = true;
    checks_.run<std::string>(
        [path](const CancelCheck& /*cancelled*/) {
            Result<std::string> end = link_target(path);
            return end ? std::move(end).value() : path; // it cannot be followed: GLib says why
        },
        [this, path, format, overwrite_changes](const std::string& written) {
            checking_ = false;
            check_file(path, written, format, overwrite_changes);
        },
        BackgroundPriority::Own);
}

// A page with a baseline checks the file itself, because the saver is always told to ignore
// GtkSourceView's own check: the file's time and size are read off the main loop and compared
// with the baseline, and the save ends with ChangedOnDisk and nothing written when they differ.
// A file that is gone is not a change (the save writes it again), and an unreadable file state
// is not a change either (the save then fails or succeeds on its own terms).
void EditorPage::check_file(const std::string& path, const std::string& written,
                            const TextFormat& format, bool overwrite_changes) {
    if (!needs_baseline_check(baseline_, path, overwrite_changes)) {
        begin_save(path, written, format);
        return;
    }
    checking_ = true;
    inspect_file(
        path, false,
        [this, ticket = guard_.ticket(), path, written, format](const FileInspection& inspection) {
            if (gtkx::AsyncGuard<EditorPage>::take(ticket) == nullptr) {
                return;
            }
            checking_ = false;
            if (baseline_ && inspection.readable &&
                changed_since_baseline(*baseline_, inspection.disk)) {
                end_save(DocumentSaver::Outcome::ChangedOnDisk, std::string());
                return;
            }
            begin_save(path, written, format);
        });
}

// `written` is the file that `path` leads to. An untitled page gets its source file here; the saver
// gives it the location after the save.
void EditorPage::begin_save(const std::string& path, const std::string& written,
                            const TextFormat& format) {
    if (text().find(kParagraphSeparator) != std::string::npos) {
        end_save(DocumentSaver::Outcome::Failed, paragraph_separator_reason());
        return;
    }
    saved_format_ = format;
    if (!file_) {
        file_ = gtkx::ObjectPtr<GtkSourceFile>::adopt(gtk_source_file_new());
    }
    auto target = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(path.c_str()));
    auto end = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(written.c_str()));
    // GtkSourceView's own changed-on-disk check is never used: the page checks the baseline.
    saver_ = std::make_unique<DocumentSaver>(
        buffer_, file_.get(), target.get(), end.get(), format, true,
        DocumentSaver::Callbacks{[this](int percent) { callbacks_.save_progress(percent); },
                                 [this](DocumentSaver::Outcome outcome, const std::string& error) {
                                     on_saved(outcome, error);
                                 }});
}

// Runs from the saver's own callback, which allows destroying the saver here.
void EditorPage::on_saved(DocumentSaver::Outcome outcome, const std::string& error) {
    saver_.reset();
    if (outcome == DocumentSaver::Outcome::Failed) {
        look_after_failure(error);
        return;
    }
    if (outcome != DocumentSaver::Outcome::Saved) {
        end_save(outcome, error);
        return;
    }
    baseline_.reset();
    file_text_.reset();
    set_merge_base(FileText{});
    undone_since_written_ = false;
    forget_read_back();
    read_file_back();
}

// A page without a baseline knows nothing of its file: one that has a file is taken for harmed. A
// save under another name that failed has left the page's own file as it was, and the look says so.
void EditorPage::look_after_failure(const std::string& error) {
    forget_read_back();
    if (!baseline_) {
        end_failed(gtk_source_file_get_location(file_.get()) == nullptr, error);
        return;
    }
    checking_ = true;
    read_back_timer_.start(read_back_limit_ms_, [this, error] {
        ++read_number_;
        end_failed(false, error);
    });
    checks_.run<SavedCheck>(
        [path = baseline_->path, saved = text(), format = saved_format_, checker = saved_checker_](
            const CancelCheck& /*cancelled*/) { return checker(path, saved, format); },
        [this, error, number = read_number_](const SavedCheck& check) {
            if (number != read_number_) {
                return;
            }
            read_back_timer_.stop();
            const std::optional<std::uint64_t> known = baseline_->stamp.hash;
            const DiskState disk{true, check.stamp.mtime_us, check.stamp.size};
            const bool as_it_was =
                check.readable && (!changed_since_baseline(*baseline_, disk) ||
                                   (known.has_value() && known == check.stamp.hash));
            if (check.readable && (as_it_was || check.same || check.cut_off)) {
                baseline_->stamp = check.stamp;
            }
            end_failed(as_it_was, error);
        },
        BackgroundPriority::Own);
}

// What the save left in the file is no version of its own: the next save writes over it unasked.
// Anything else there is another program's, or cannot be read: the page keeps what it knew of its
// file, and the next save asks.
void EditorPage::end_failed(bool as_it_was, const std::string& error) {
    if (!as_it_was) {
        file_text_.reset();
        set_merge_base(FileText{});
        in_no_file_ = true;
        checking_ = true; // still saving when the flag comes, so nobody hears of it twice
        gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(buffer_), TRUE);
    }
    checking_ = false;
    end_save(DocumentSaver::Outcome::Failed, error);
}

// The answers still to come are of a file or a text that is no longer the page's.
void EditorPage::forget_read_back() {
    ++read_number_;
    read_back_ = ReadBack::None;
}

// The location is borrowed. The text is copied for the worker, on a thread of its own because a
// network share may never answer; the scope drops the answer when the page goes. The text can be
// edited meanwhile: the buffer's own flag tells.
void EditorPage::read_file_back() {
    GFile* location = gtk_source_file_get_location(file_.get()); // borrowed
    char* raw = location != nullptr ? g_file_get_path(location) : nullptr;
    if (raw == nullptr) {
        in_no_file_ = false;
        file_text_ = text_mark();
        before_merge_.reset();
        end_save(DocumentSaver::Outcome::Saved, std::string());
        return;
    }
    const std::string path = gtkx::take_string(raw);
    if (before_merge_ && before_merge_->baseline.path != path) {
        before_merge_.reset(); // the file that was merged is as it was
    }
    reading_back_ = true;
    other_format_ = false;
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view_), TRUE);
    read_back_timer_.start(read_back_limit_ms_, [this] {
        read_back_ = ReadBack::Unreadable;
        end_read_back();
    });
    const auto saved = std::make_shared<const std::string>(text());
    const auto mark = std::make_shared<TextMark>(); // the worker fills it in before it answers
    mark->characters = gtk_text_buffer_get_char_count(GTK_TEXT_BUFFER(buffer_));
    checks_.run<SavedCheck>(
        [path, saved, mark, format = saved_format_,
         checker = saved_checker_](const CancelCheck& /*cancelled*/) {
            mark->hash = hash_bytes(saved->data(), saved->size());
            return checker(path, *saved, format);
        },
        [this, path, saved, mark, number = read_number_](SavedCheck check) {
            if (number != read_number_) {
                return;
            }
            if (check.readable && check.same) {
                file_text_ = other_format_ ? std::nullopt : std::optional<TextMark>(*mark);
                set_merge_base(FileText{saved, saved_format_});
                before_merge_.reset();
            }
            if (reading_back_) {
                on_read_back(path, check);
            } else {
                on_late_read_back(path, check);
            }
        },
        BackgroundPriority::Own);
}

// The baseline of a file that holds something else is that something: when it changes again,
// another program did it, and the next save asks first.
void EditorPage::take_read_back(const std::string& path, const SavedCheck& check) {
    if (!check.readable) {
        read_back_ = ReadBack::Unreadable;
        return;
    }
    read_back_ = check.same ? ReadBack::Same : ReadBack::Differs;
    baseline_ = Baseline{path, check.stamp};
}

void EditorPage::on_read_back(const std::string& path, const SavedCheck& check) {
    read_back_timer_.stop();
    take_read_back(path, check);
    end_read_back();
}

// Still saving when the flag that the saver took away comes back, or one that an edit set goes
// after its Undo, so nobody hears of it here.
void EditorPage::end_read_back() {
    in_no_file_ = read_back_ != ReadBack::Same;
    if (in_no_file_) {
        gtk_text_buffer_set_modified(GTK_TEXT_BUFFER(buffer_), TRUE);
    } else {
        settle_modified();
    }
    reading_back_ = false;
    if (in_no_file_ && undone_since_written_) {
        look_behind_merge();
    }
    end_save(read_back_ == ReadBack::Same      ? DocumentSaver::Outcome::Saved
             : read_back_ == ReadBack::Differs ? DocumentSaver::Outcome::NotKept
                                               : DocumentSaver::Outcome::NotReadBack,
             std::string());
}

// The document has been edited since the save ended without an answer; when the file is right and
// the text is still what was saved, it is saved now. While another save is under way the answer
// waits for nothing: that save has its own, and if it fails the document stays edited.
void EditorPage::on_late_read_back(const std::string& path, const SavedCheck& check) {
    if (saving()) {
        return;
    }
    take_read_back(path, check);
    if (read_back_ == ReadBack::Same) {
        in_no_file_ = false;
        settle_modified();
    } else if (undone_since_written_) {
        look_behind_merge();
    }
    if (callbacks_.read_back_late) {
        callbacks_.read_back_late();
    }
}

// Saving is never started for a read-only page, so the page is editable again afterwards. The
// page's callback runs last, because it may destroy the page.
void EditorPage::end_save(DocumentSaver::Outcome outcome, const std::string& error) {
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view_), TRUE);
    if (edited_while_writing_ && gtk_text_buffer_get_modified(buffer) == FALSE) {
        gtk_text_buffer_set_modified(buffer, TRUE); // the handler passes it on
    } else {
        const bool modified = gtk_text_buffer_get_modified(buffer) != FALSE;
        if (modified != modified_before_save_) {
            callbacks_.modified(modified);
        }
    }
    if (in_no_file_) {
        callbacks_.edited(); // the text needs a recovery copy
    }
    std::function<void(DocumentSaver::Outcome, const std::string&)> saved = callbacks_.saved;
    saved(outcome, error);
}

} // namespace vermilion::ui
