// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Carries the diff window's choices into the document, and watches what it compared.

#include "ui/compare_target.h"

#include <utility>
#include <vector>

#include "core/diff_messages.h"
#include "core/file_stamp.h"
#include "core/quick_compare.h"
#include "core/text_merge.h"
#include "core/translate.h"
#include "ui/editor_page.h"
#include "ui/file_inspector.h"
#include "ui/file_watcher.h"
#include "ui/glib_timer.h"
#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

namespace {

// What a comparison listens to. The file is looked at once at the start and again after each event:
// only another time or size counts, since one save makes several events.
class CompareWatch {
public:
    CompareWatch(std::function<void(const std::string&)> changed) : changed_(std::move(changed)) {}

    void follow_text(GtkSourceBuffer* buffer, std::string_view name) {
        texts_.push_back(gtkx::connect<void(GtkTextBuffer*)>(
            buffer, "changed",
            [this, note = changed_note(name)](GtkTextBuffer*) { changed_(note); }));
    }

    void follow_file(const std::string& path) {
        path_ = path;
        look();
        watcher_ = std::make_unique<FileWatcher>(std::make_unique<GlibTimer>(), [this] { look(); });
        watcher_->watch(path);
    }

private:
    void look() {
        inspect_file(path_, false, [ticket = guard_.ticket()](const FileInspection& seen) {
            CompareWatch* self = gtkx::AsyncGuard<CompareWatch>::take(ticket);
            if (self == nullptr || !seen.readable) {
                return;
            }
            if (!self->first_) {
                self->first_ = seen.disk;
            } else if (seen.disk.exists != self->first_->exists ||
                       seen.disk.mtime_us != self->first_->mtime_us ||
                       seen.disk.size != self->first_->size) {
                self->changed_(changed_note(tr(kDiskName)));
            }
        });
    }

    std::function<void(const std::string&)> changed_;
    std::vector<gtkx::SignalConnection> texts_;
    std::string path_;
    std::optional<DiskState> first_;
    std::unique_ptr<FileWatcher> watcher_;
    gtkx::AsyncGuard<CompareWatch> guard_{this}; // last member: it goes first
};

} // namespace

void CompareTarget::taken(DiffRequest& request, bool disk) {
    const EditorPage* page = tabs_.editor(id_); // borrowed
    if (page == nullptr) {
        return;
    }
    edits_ = page->edits();
    if (disk) {
        request.places = page->open_places();
        if (!request.places.empty()) {
            request.places_of = page->merge_base();
        }
    }
}

void CompareTarget::join(DiffLauncher::Request& request, std::string file,
                         std::optional<DocumentId> other) {
    auto self = shared_from_this();
    request.target.can_change = [self] { return self->can_change(); };
    request.target.choose = [self](const DiffLauncher::Made& made) { return self->choose(made); };
    request.target.take_back = [self] { return self->take_back(); };
    request.watch = [self, file = std::move(file),
                     other](std::function<void(const std::string&)> changed) {
        auto watch = std::make_shared<CompareWatch>(std::move(changed));
        if (const EditorPage* page = self->tabs_.editor(self->id_)) {
            watch->follow_text(page->buffer(), tr(kEditorName));
        }
        if (const EditorPage* page = other ? self->tabs_.editor(*other) : nullptr) {
            watch->follow_text(page->buffer(), tr(kLastTabName));
        }
        if (!file.empty()) {
            watch->follow_file(file);
        }
        return std::shared_ptr<void>(watch);
    };
}

bool CompareTarget::can_change() const {
    const EditorPage* page = tabs_.editor(id_); // borrowed
    return page != nullptr && (page->busy() || page->editable());
}

bool CompareTarget::choose(const DiffLauncher::Made& made) {
    EditorPage* page = tabs_.editor(id_); // borrowed
    if (page == nullptr) {
        return false;
    }
    EditorPage::Choice choice;
    choice.edits = edits_;
    if (made.edit) {
        const std::string text = passage_ ? passage_->text() : page->text();
        TextEdit edit = edits_in_characters(text, {*made.edit}).front();
        const std::size_t start = passage_ ? passage_->start() : 0;
        edit.begin += start;
        edit.end += start;
        choice.edit = std::move(edit);
    }
    if (made.places_hold) {
        choice.their_end = made.change.a_end;
        if (made.change.place != kNoPlace) {
            choice.place = made.change.place;
        }
    }
    if (!page->choose(choice)) {
        return false;
    }
    decided_(id_);
    return true;
}

bool CompareTarget::take_back() {
    EditorPage* page = tabs_.editor(id_); // borrowed
    if (page == nullptr || !page->take_back()) {
        return false;
    }
    decided_(id_);
    return true;
}

} // namespace vermilion::ui
