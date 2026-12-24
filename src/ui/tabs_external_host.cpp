// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The window's side of the external-change controller: it reaches the pages through the tabs.

#include "ui/tabs_external_host.h"

#include <utility>

#include "core/external_messages.h"
#include "core/result.h"
#include "core/settings_keys.h"
#include "core/translate.h"
#include "ui/banner_offer.h"
#include "ui/check_question.h"
#include "ui/close_dialog.h"

namespace vermilion::ui {

TabsExternalHost::TabsExternalHost(GtkWindow* parent, DocumentTabs& tabs, SettingsFile& settings,
                                   std::function<void(const std::string&)> message,
                                   std::function<void(DocumentId)> show_diff,
                                   std::function<void(DocumentId)> save_again)
    : parent_(parent), tabs_(tabs), settings_(settings), message_(std::move(message)),
      show_diff_(std::move(show_diff)), save_again_(std::move(save_again)) {}

std::optional<ExternalChangeHost::PageState> TabsExternalHost::page_state(DocumentId id) const {
    EditorPage* page = tabs_.editor(id); // borrowed
    if (page == nullptr) {
        return std::nullopt;
    }
    ExternalChangeHost::PageState state;
    state.quiet = page->quiet();
    state.baseline = page->baseline();
    state.not_as_saved = page->read_back() == EditorPage::ReadBack::Differs;
    return state;
}

void TabsExternalHost::set_baseline(DocumentId id, const FileStamp& stamp) {
    EditorPage* page = tabs_.editor(id); // borrowed
    if (page != nullptr) {
        page->set_baseline_stamp(stamp);
    }
}

void TabsExternalHost::show_banner(DocumentId id, BannerOffer offer) {
    EditorPage* page = tabs_.editor(id); // borrowed
    if (page == nullptr) {
        return;
    }
    page->show_banner(std::move(offer));
}

std::shared_ptr<const std::string> TabsExternalHost::merge_base(DocumentId id) const {
    const EditorPage* page = tabs_.editor(id); // borrowed
    return page != nullptr ? page->merge_base() : nullptr;
}

std::optional<MergeTexts> TabsExternalHost::begin_merge(DocumentId id) {
    EditorPage* page = tabs_.editor(id); // borrowed
    std::optional<MergeTexts> texts = page != nullptr ? page->begin_merge() : std::nullopt;
    if (texts) {
        tabs_.note_lock();
    }
    return texts;
}

void TabsExternalHost::give_up_merge(DocumentId id) {
    EditorPage* page = tabs_.editor(id); // borrowed
    if (page != nullptr) {
        page->give_up_merge();
        tabs_.note_lock();
    }
}

bool TabsExternalHost::end_merge(DocumentId id, const GatheredEdits& edits, const FileStamp& stamp,
                                 FileText theirs, const std::vector<DiffPlace>& places) {
    EditorPage* page = tabs_.editor(id); // borrowed
    const bool ended = page != nullptr && page->end_merge(edits, stamp, std::move(theirs), places);
    tabs_.note_lock();
    return ended;
}

std::size_t TabsExternalHost::undecided(DocumentId id) const {
    const EditorPage* page = tabs_.editor(id); // borrowed
    return page != nullptr ? page->undecided() : 0;
}

void TabsExternalHost::decide_all(DocumentId id) {
    EditorPage* page = tabs_.editor(id); // borrowed
    if (page != nullptr) {
        page->decide_all();
    }
}

void TabsExternalHost::hide_banner(DocumentId id) {
    EditorPage* page = tabs_.editor(id); // borrowed
    if (page != nullptr) {
        page->hide_banner();
    }
}

bool TabsExternalHost::reload(DocumentId id, const ScanResult& scan, const std::string& message) {
    return tabs_.reload(id, scan, message);
}

void TabsExternalHost::mark_modified(DocumentId id) {
    tabs_.mark_modified(id);
}

void TabsExternalHost::deleted_on_disk(DocumentId id) {
    tabs_.note_deleted_on_disk(id);
}

void TabsExternalHost::back_on_disk(DocumentId id) {
    tabs_.note_back_on_disk(id);
}

void TabsExternalHost::ask_reload_anyway(const std::string& message, const std::string& detail,
                                         std::function<void()> go) {
    ask_discard(parent_, message, detail, tr("Reload Anyway"), std::move(go));
}

void TabsExternalHost::ask_reload(const std::string& message, const std::string& detail,
                                  const std::string& go_label, bool offer_dont_ask,
                                  std::function<void(bool)> go) {
    if (!offer_dont_ask) {
        ask_discard(parent_, message, detail, go_label, [go = std::move(go)] { go(false); });
        return;
    }
    ask_with_check(parent_, message, detail, go_label, dont_ask_again_label(),
                   [go = std::move(go)](bool chose_go, bool ticked) {
                       if (chose_go) {
                           go(ticked);
                       }
                   });
}

bool TabsExternalHost::confirm_large_reload() const {
    return settings_.get_bool(settings::kFilesGroup, settings::kConfirmLargeReload,
                              settings::kConfirmLargeReloadDefault);
}

void TabsExternalHost::set_confirm_large_reload(bool confirm) {
    settings_.set_bool(settings::kFilesGroup, settings::kConfirmLargeReload, confirm);
    const Status saved = settings_.save();
    if (!saved.is_ok()) {
        message_(settings_save_failed_message(saved.error().message));
    }
}

void TabsExternalHost::save_again(DocumentId id) {
    if (save_again_) {
        save_again_(id);
    }
}

void TabsExternalHost::message(const std::string& text) {
    message_(text);
}

void TabsExternalHost::show_diff(DocumentId id) {
    if (show_diff_) {
        show_diff_(id);
    }
}

} // namespace vermilion::ui
