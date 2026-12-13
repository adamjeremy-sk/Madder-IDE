// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// File > Reload from Disk and the banner's Reload: the user's own reload of a document from its
// file, with the size question first for a file over the large-file limit (F12).

#include <memory>
#include <string>
#include <utility>

#include "core/external_messages.h"
#include "core/open_messages.h"
#include "ui/external_change_controller.h"

namespace vermilion::ui {

namespace {

// Keeps a guard ticket until the last copy of the holder is gone. The answer of a question may
// never come (Cancel), and a ticket must be given back exactly once.
class TicketHolder {
public:
    explicit TicketHolder(gpointer ticket) : ticket_(ticket) {}
    ~TicketHolder() { gtkx::AsyncGuard<ExternalChangeController>::free_ticket(ticket_); }

    TicketHolder(const TicketHolder&) = delete;
    TicketHolder& operator=(const TicketHolder&) = delete;

    // The controller, or nullptr once it is gone.
    ExternalChangeController* owner() const {
        return gtkx::AsyncGuard<ExternalChangeController>::peek(ticket_);
    }

private:
    gpointer ticket_;
};

} // namespace

void ExternalChangeController::reload_from_disk(DocumentId id) {
    const DocumentRecord* record = list_.find(id);
    std::optional<ExternalChangeHost::PageState> state = host_.page_state(id);
    if (record == nullptr || record->path.empty() || !state) {
        return;
    }
    if (!state->quiet || running_.count(id) != 0) {
        host_.message(reload_busy_message(record->title));
        return;
    }
    running_.insert(id);
    std::string path = record->path;
    gpointer ticket = guard_.ticket();
    inspect_file(path, false, [this, id, path, ticket](const FileInspection& seen) {
        if (gtkx::AsyncGuard<ExternalChangeController>::take(ticket) == nullptr) {
            return;
        }
        on_reload_inspected(id, path, seen);
    });
}

void ExternalChangeController::on_reload_inspected(DocumentId id, const std::string& path,
                                                   const FileInspection& seen) {
    const DocumentRecord* record = list_.find(id);
    std::optional<ExternalChangeHost::PageState> state = host_.page_state(id);
    if (record == nullptr || !state) {
        running_.erase(id);
        wanted_.erase(id);
        return;
    }
    if (record->path != path) {
        running_.erase(id);
        return;
    }
    if (!state->quiet) {
        running_.erase(id);
        host_.message(reload_busy_message(record->title));
        return;
    }
    if (!seen.readable) {
        running_.erase(id);
        host_.message(reload_failed_message(record->title));
        return;
    }
    if (!seen.disk.exists) {
        running_.erase(id);
        host_.message(reload_missing_message(record->title));
        return;
    }
    if (!over_large_file_limit(seen.disk.size, large_file_limit_mb_)) {
        ask_before_reload(id, seen.disk.size, false);
        return;
    }
    const OpenQuestion question = large_file_question(record->title, seen.disk.size);
    running_.erase(id);
    auto holder = std::make_shared<TicketHolder>(guard_.ticket());
    const std::uint64_t size = seen.disk.size;
    host_.ask_reload_anyway(question.message, question.detail, [holder, id, size] {
        ExternalChangeController* self = holder->owner();
        if (self != nullptr) {
            self->large_reload_confirmed(id, size);
        }
    });
}

// The rest of the user's reload once the size is settled. When the size question was asked, the
// question about a large file is left out; the one about unsaved changes stays.
void ExternalChangeController::ask_before_reload(DocumentId id, std::uint64_t size,
                                                 bool large_asked) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr) {
        running_.erase(id);
        return;
    }
    const ReloadAsk ask =
        reload_ask(record->modified, size, host_.confirm_large_reload() && !large_asked);
    if (ask == ReloadAsk::Nothing) {
        by_hand_.insert(id);
        start_scan(id, false);
        return;
    }
    const ReloadQuestion question = reload_question(record->title, ask, size);
    running_.erase(id);
    auto holder = std::make_shared<TicketHolder>(guard_.ticket());
    host_.ask_reload(question.message, question.detail, question.go, ask == ReloadAsk::LargeFile,
                     [holder, id, ask](bool dont_ask) {
                         ExternalChangeController* self = holder->owner();
                         if (self != nullptr) {
                             self->reload_confirmed(id, ask == ReloadAsk::LargeFile && dont_ask);
                         }
                     });
}

// The answer of the size question may come late: the page must still be there and quiet.
void ExternalChangeController::large_reload_confirmed(DocumentId id, std::uint64_t size) {
    const DocumentRecord* record = list_.find(id);
    std::optional<ExternalChangeHost::PageState> state = host_.page_state(id);
    if (record == nullptr || !state) {
        return;
    }
    if (!state->quiet || running_.count(id) != 0) {
        host_.message(reload_busy_message(record->title));
        return;
    }
    running_.insert(id);
    ask_before_reload(id, size, true);
}

void ExternalChangeController::reload_confirmed(DocumentId id, bool stop_asking) {
    if (stop_asking) {
        host_.set_confirm_large_reload(false);
    }
    const DocumentRecord* record = list_.find(id);
    std::optional<ExternalChangeHost::PageState> state = host_.page_state(id);
    if (record == nullptr || !state) {
        return;
    }
    if (!state->quiet || running_.count(id) != 0) {
        host_.message(reload_busy_message(record->title));
        return;
    }
    running_.insert(id);
    by_hand_.insert(id);
    start_scan(id, false);
}

// The banner's Reload: a file over the large-file limit asks the size question first; any other
// file, also one that could not be looked at, goes to the scan, which says what it finds.
void ExternalChangeController::on_banner_inspected(DocumentId id, const std::string& path,
                                                   const FileInspection& seen) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr || record->path != path) {
        running_.erase(id);
        return;
    }
    if (!seen.readable || !seen.disk.exists ||
        !over_large_file_limit(seen.disk.size, large_file_limit_mb_)) {
        start_scan(id, false);
        return;
    }
    const OpenQuestion question = large_file_question(record->title, seen.disk.size);
    running_.erase(id);
    auto holder = std::make_shared<TicketHolder>(guard_.ticket());
    host_.ask_reload_anyway(question.message, question.detail, [holder, id] {
        ExternalChangeController* self = holder->owner();
        if (self != nullptr) {
            self->banner_large_confirmed(id);
        }
    });
}

void ExternalChangeController::banner_large_confirmed(DocumentId id) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr || running_.count(id) != 0) {
        return;
    }
    running_.insert(id);
    start_scan(id, false);
}

} // namespace vermilion::ui
