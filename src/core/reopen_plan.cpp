// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// At a start, which of the last tabs' files open, which are skipped, and the status line for them.

#include "core/reopen_plan.h"

#include <glib.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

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

} // namespace

ReopenPlan plan_reopen(const LastTabs& tabs,
                       const std::function<PathKind(const std::string&)>& classify) {
    ReopenPlan plan;
    const std::vector<std::size_t> places = places_to_look_at(tabs);
    plan.over_limit = tabs.paths.size() - places.size();
    for (const std::size_t i : places) {
        const std::string& path = tabs.paths[i];
        switch (classify(path)) {
        case PathKind::File:
            if (std::find(plan.paths.begin(), plan.paths.end(), path) == plan.paths.end()) {
                plan.paths.push_back(path);
            }
            if (i == tabs.active) {
                plan.active = path;
            }
            break;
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
    }
    if (!plan.active.has_value() && !plan.paths.empty()) {
        plan.active = plan.paths.front();
    }
    return plan;
}

std::string reopen_message(const ReopenPlan& plan) {
    if (plan.messages.empty() && plan.over_limit == 0) {
        return std::string();
    }
    std::string text = "Not reopened: ";
    for (std::size_t i = 0; i < plan.messages.size(); ++i) {
        if (i != 0) {
            text += "; ";
        }
        text += plan.messages[i];
    }
    if (plan.over_limit != 0) {
        if (!plan.messages.empty()) {
            text += "; ";
        }
        text += std::to_string(plan.over_limit);
        text += plan.over_limit == 1 ? " file" : " files";
        text += " over the limit of " + std::to_string(kReopenLimit);
    }
    return text;
}

} // namespace vermilion
