// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// TabHistory: the documents in the order in which they were last active.

#include "core/tab_history.h"

#include <algorithm>
#include <optional>

#include "core/document_list.h"

namespace vermilion {

void TabHistory::follow(const DocumentList& list) {
    order_.erase(std::remove_if(order_.begin(), order_.end(),
                                [&list](DocumentId id) { return list.find(id) == nullptr; }),
                 order_.end());
    const std::optional<DocumentId> active = list.active();
    if (!active || (!order_.empty() && order_.front() == *active)) {
        return;
    }
    order_.erase(std::remove(order_.begin(), order_.end(), *active), order_.end());
    order_.insert(order_.begin(), *active);
}

void TabHistory::forget_others() {
    if (order_.size() > 1) {
        order_.resize(1);
    }
}

std::optional<DocumentId> TabHistory::last() const {
    if (order_.size() < 2) {
        return std::nullopt;
    }
    return order_[1];
}

} // namespace vermilion
