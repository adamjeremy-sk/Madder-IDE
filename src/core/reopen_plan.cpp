// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// At a start, which of the last tabs' files open, which are skipped, and the status line for them.

#include "core/reopen_plan.h"

#include <glib.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/translate.h"

namespace vermilion {

namespace {

std::string display_path(const std::string& path) {
    g_autofree char* display = g_filename_display_name(path.c_str());
    return std::string(display);
}

// The places in `tabs.paths` that a start looks at, in tab order (plan_reopen).
std::vector<std::size_t> places_to_look_at(const LastTabs& tabs) {
    std::vector<std::size_t> places;
    const std::size_t count = tabs.paths.size();
    if (count <= kReopenLimit) {
        for (std::size_t i = 0; i < count; ++i) {
            places.push_back(i);
        }
        return places;
    }
    const bool active_past = tabs.active >= kReopenLimit && tabs.active < count;
    const std::size_t first = active_past ? kReopenLimit - 1 : kReopenLimit;
    for (std::size_t i = 0; i < first; ++i) {
        places.push_back(i);
    }
    if (active_past) {
        places.push_back(tabs.active);
    }
    return places;
}

// The first of the plan's files that is open; null when none is. Borrowed from `list`.
const DocumentRecord* first_open(const ReopenPlan& plan, const DocumentList& list) {
    for (const std::string& path : plan.paths) {
        if (const DocumentRecord* record = list.find_by_path(path)) {
            return record;
        }
    }
    return nullptr;
}

// The tab in front, when it has no changes; null otherwise. Borrowed from `list`.
const DocumentRecord* unchanged_front(const DocumentList& list) {
    const std::optional<DocumentId> active = list.active();
    const DocumentRecord* front = active ? list.find(*active) : nullptr;
    return front != nullptr && !front->modified ? front : nullptr;
}

} // namespace

ReopenPlan plan_reopen(const LastTabs& tabs) {
    ReopenPlan plan;
    const std::vector<std::size_t> places = places_to_look_at(tabs);
    plan.over_limit = tabs.paths.size() - places.size();
    for (const std::size_t i : places) {
        const std::string& path = tabs.paths[i];
        if (std::find(plan.paths.begin(), plan.paths.end(), path) == plan.paths.end()) {
            plan.paths.push_back(path);
        }
        if (i == tabs.active) {
            plan.active = path;
        }
    }
    if (!plan.active.has_value() && !plan.paths.empty()) {
        plan.active = plan.paths.front();
    }
    return plan;
}

void not_reopened(ReopenPlan& plan, const std::string& path, PathKind kind) {
    switch (kind) {
    case PathKind::File:
        return;
    case PathKind::Missing:
        plan.messages.push_back(missing_no_terminal_message(display_path(path)));
        break;
    case PathKind::Directory:
        plan.messages.push_back(directory_message(display_path(path)));
        break;
    case PathKind::Other:
        plan.messages.push_back(not_regular_message(display_path(path)));
        break;
    }
    plan.paths.erase(std::remove(plan.paths.begin(), plan.paths.end(), path), plan.paths.end());
    if (plan.active == path) {
        plan.active.reset();
        if (!plan.paths.empty()) {
            plan.active = plan.paths.front();
        }
    }
}

std::optional<DocumentId> tab_to_select(ReopenPlan& plan, const DocumentList& list,
                                        const std::vector<std::string>& waiting) {
    if (!plan.active) {
        return std::nullopt;
    }
    if (plan.stand_in) {
        const DocumentRecord* front = unchanged_front(list);
        // The blank page that stood in is closed by the first file that comes, which is then in
        // front.
        const bool followed = front != nullptr && list.find(*plan.stand_in) == nullptr &&
                              front == first_open(plan, list);
        if (front == nullptr || (front->id != *plan.stand_in && !followed)) {
            plan.active.reset();
            return std::nullopt;
        }
        plan.stand_in = front->id;
    }
    std::optional<DocumentId> chosen;
    const DocumentRecord* wanted = list.find_by_path(*plan.active);
    if (wanted != nullptr) {
        chosen = wanted->id;
    } else if (!plan.stand_in) {
        const DocumentRecord* first = first_open(plan, list);
        chosen = first != nullptr ? std::optional(first->id) : std::nullopt;
        plan.stand_in = chosen ? chosen : list.active();
    }
    const bool comes = std::find(waiting.begin(), waiting.end(), *plan.active) != waiting.end();
    if (wanted != nullptr || !comes || !plan.stand_in) {
        plan.active.reset();
    }
    return chosen;
}

std::optional<std::string> active_not_come(const ReopenPlan& plan, const DocumentList& list) {
    const DocumentRecord* front = unchanged_front(list);
    if (front == nullptr || (plan.stand_in && plan.stand_in != front->id)) {
        return std::nullopt;
    }
    return plan.active;
}

std::string reopen_message(const ReopenPlan& plan) {
    if (plan.messages.empty() && plan.over_limit == 0) {
        return std::string();
    }
    std::vector<std::string> reasons = plan.messages;
    if (plan.over_limit != 0) {
        reasons.push_back(fill(
            tr_count("{count} file over the limit of {limit}",
                     "{count} files over the limit of {limit}", plan.over_limit),
            {{"count", std::to_string(plan.over_limit)}, {"limit", std::to_string(kReopenLimit)}}));
    }
    std::string list;
    for (const std::string& reason : reasons) {
        list += (list.empty() ? "" : "; ") + reason;
    }
    // Translators: {reasons} is one or more, with "; " between them.
    return fill(tr("Not reopened: {reasons}"), {{"reasons", list}});
}

} // namespace vermilion
