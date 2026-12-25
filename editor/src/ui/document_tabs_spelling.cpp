// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// DocumentTabs and spell checking: each page's adapter and right-click menu, made with the page.

#include "ui/document_tabs.h"

#include <memory>

#include "ui/document_tabs_page.h"

namespace vermilion::ui {

void DocumentTabs::set_spell_checker(SpellChecker* checker) {
    spell_ = checker;
    for (const std::unique_ptr<Page>& page : pages_) {
        page->spell_menu.reset();
        page->spell.reset();
        attach_spelling(*page);
    }
}

// The adapter waits while the page loads or is locked (a Replace All job edits it in slices).
void DocumentTabs::attach_spelling(Page& page) {
    if (spell_ == nullptr) {
        return;
    }
    EditorPage& editor = page.editor;
    page.spell = std::make_unique<SpellAdapter>(editor.buffer(), editor.view(), *spell_, [&editor] {
        return editor.loading() || editor.locked();
    });
    page.spell_menu = std::make_unique<SpellMenu>(
        editor.view(), *page.spell, *spell_,
        [this](const std::string& message) { callbacks_.message(message); });
}

SpellAdapter* DocumentTabs::spelling(DocumentId id) const {
    Page* page = find_page(id);
    return page != nullptr ? page->spell.get() : nullptr;
}

SpellAdapter* DocumentTabs::active_spelling() const {
    std::optional<DocumentId> active = list_.active();
    return active ? spelling(*active) : nullptr;
}

} // namespace vermilion::ui
