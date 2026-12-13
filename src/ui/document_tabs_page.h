// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// DocumentTabs::Page, an editor page and the document it shows, for the files of DocumentTabs.

#pragma once

#include <utility>

#include "core/document_list.h"
#include "ui/document_tabs.h"
#include "ui/editor_page.h"

namespace vermilion::ui {

struct DocumentTabs::Page {
    Page(DocumentId document, EditorPage::Callbacks callbacks)
        : id(document), editor(std::move(callbacks)) {}

    DocumentId id;
    EditorPage editor;
    // Set by add_file() until the first load ends: only that load tells Callbacks::opened.
    bool first_load = false;
};

} // namespace vermilion::ui
