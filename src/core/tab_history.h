// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The order in which the person was in the tabs: Rearview Diff compares with the last one (LB-41).

#pragma once

#include <optional>
#include <vector>

#include "core/document_list.h"

namespace vermilion {

// The open documents that have been active, the newest first.
class TabHistory {
public:
    // `list`'s active document is the one the person is in now: it goes to the front, and every
    // document that `list` no longer holds is forgotten. Nothing moves when it is there already.
    void follow(const DocumentList& list);

    // Forgets every document but the front one: the tabs that a start reopened were opened by the
    // program, and the person has been in none of them.
    void forget_others();

    // The document the person was in before the one they are in now; nothing when there is none.
    // Once it is closed, the one before it.
    std::optional<DocumentId> last() const;

private:
    std::vector<DocumentId> order_;
};

} // namespace vermilion
