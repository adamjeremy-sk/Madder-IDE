// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A time limit on the look at a document's file before its tab closes or the window quits.

#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <memory>

#include "core/document_list.h"
#include "core/external_change.h"
#include "ui/glib_timer.h"

namespace vermilion::ui {

// How long the look at a document's file may take before a close or a quit asks the plain
// "Save changes?" question without it, in milliseconds (Adam, 2026-12-11: 5 seconds).
inline constexpr unsigned kLookLimitMs = 5000;

// Gives each look at a document's file (ExternalChangeController::look, which SaveController
// reaches through its Callbacks::look) a time limit, so that a file on a stuck disk, or a read
// that never ends, cannot stop a close or a quit (LB-3): past the limit the answer is
// FileLook::Unknown, which asks the usual question. Main thread only.
class LookLimit {
public:
    // A look: calls its `done` once with what it found, or never.
    using Look = std::function<void(DocumentId, std::function<void(FileLook)>)>;

    // `look` may be empty: then every answer is Unknown at once. limit_ms: kLookLimitMs in the
    // program; the tests pass shorter limits.
    LookLimit(Look look, unsigned limit_ms);
    // Drops every answer still to come: no `done` runs after this, and an answer of the look that
    // comes later is ignored.
    ~LookLimit();

    LookLimit(const LookLimit&) = delete;
    LookLimit& operator=(const LookLimit&) = delete;

    // Calls look(id, ...), then `done` exactly once: with the look's answer when it comes within
    // limit_ms, or with FileLook::Unknown, from the main loop, once limit_ms has passed without
    // one (an answer after that is dropped). An answer the look gives inside the call reaches
    // `done` before start() returns. Without a look, done(FileLook::Unknown) before start()
    // returns. `done` may destroy this object.
    void start(DocumentId id, std::function<void(FileLook)> done);

    // How many looks have not been answered yet.
    std::size_t waiting() const { return waiting_.size(); }

private:
    // One look that has not been answered yet: its `done` and its timer.
    struct Waiting {
        std::function<void(FileLook)> done;
        std::unique_ptr<GlibTimer> timer;
    };

    // The answer for look number `number` (the look's, or Unknown from its timer): the first one
    // is handed to its `done`, any later one is dropped.
    void answer(unsigned number, FileLook look);

    Look look_;
    unsigned limit_ms_;
    unsigned next_ = 0; // the number of the last look started
    std::map<unsigned, Waiting> waiting_;
    // The looks' answers reach this object through it; it holds nullptr once the object is gone.
    std::shared_ptr<LookLimit*> self_;
};

} // namespace vermilion::ui
