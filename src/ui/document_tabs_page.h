// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// DocumentTabs::Page, an editor page and the document it shows, for the files of DocumentTabs.

#pragma once

#include <utility>

#include <memory>

#include "core/document_list.h"
#include "ui/document_tabs.h"
#include "ui/editor_page.h"
#include "ui/spell_adapter.h"
#include "ui/spell_menu.h"

namespace vermilion::ui {

struct DocumentTabs::Page {
    Page(DocumentId document, EditorPage::Callbacks callbacks)
        : id(document), editor(std::move(callbacks)) {}

    DocumentId id;
    EditorPage editor;
    // Set by add_file() until the first load ends: only that load tells Callbacks::opened.
    bool first_load = false;
    // Spell checking of the page and its right-click menu, while the tabs have a checker; declared
    // after `editor`, whose buffer and view they use, so they go first.
    std::unique_ptr<SpellAdapter> spell;
    std::unique_ptr<SpellMenu> spell_menu;
};

} // namespace vermilion::ui
