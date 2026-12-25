// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The open document that stands on the right of a comparison: the choices made in the diff window
// go into its text, and the window hears when a text it compared has changed.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "core/diff_job.h"
#include "ui/diff_launcher.h"
#include "ui/document_tabs.h"
#include "ui/text_passage.h"

namespace vermilion::ui {

// One for each request of the diff window; the request's functions keep it alive. Main loop only.
class CompareTarget : public std::enable_shared_from_this<CompareTarget> {
public:
    // `tabs` (borrowed) must outlive it. `passage`: the part of the document that is compared; the
    // whole text without one. `decided` is called after a choice, or one taken back, with the
    // document's id: its open places may be other ones now.
    CompareTarget(DocumentTabs& tabs, DocumentId id, std::shared_ptr<TextPassage> passage,
                  std::function<void(DocumentId)> decided)
        : tabs_(tabs), id_(id), passage_(std::move(passage)), decided_(std::move(decided)) {}

    // Call it in the request's take(): the text as it is now is the one compared. With the file on
    // disk on the left (`disk`), the document's open places go into the request.
    void taken(DiffRequest& request, bool disk);

    // Puts the target into `request`, and the watch of the document, of `file` (a path, or empty)
    // and of another open document `other`.
    void join(DiffLauncher::Request& request, std::string file, std::optional<DocumentId> other);

private:
    bool can_change() const;
    bool choose(const DiffLauncher::Made& made);
    bool take_back();

    DocumentTabs& tabs_;
    DocumentId id_;
    std::shared_ptr<TextPassage> passage_;
    std::function<void(DocumentId)> decided_;
    std::uint64_t edits_ = 0; // EditorPage::edits() of the text compared
};

} // namespace vermilion::ui
