// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The file tabs open at the last quit: collected at the quit and kept in state.ini.

#include "core/last_tabs.h"

#include <glib.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/batch_place.h"
#include "core/editor_program.h"

namespace vermilion {

namespace {

std::optional<std::string> path_of_uri(const std::string& uri) {
    g_autoptr(GError) error = nullptr;
    g_autofree char* host = nullptr;
    g_autofree char* path = g_filename_from_uri(uri.c_str(), &host, &error);
    if (path == nullptr || host != nullptr) {
        return std::nullopt;
    }
    return std::string(path);
}

std::optional<std::string> uri_of_path(const std::string& path) {
    g_autoptr(GError) error = nullptr;
    g_autofree char* uri = g_filename_to_uri(path.c_str(), nullptr, &error);
    if (uri == nullptr) {
        return std::nullopt;
    }
    return std::string(uri);
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') {
            lines.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    lines.push_back(text.substr(start));
    return lines;
}

} // namespace

std::string default_state_path() {
    g_autofree char* built = g_build_filename(g_get_user_state_dir(), program().folder.c_str(),
                                              "state.ini", static_cast<char*>(nullptr));
    return built;
}

LastTabs collect_last_tabs(const std::vector<DocumentId>& order,
                           std::optional<DocumentId> active_id, const DocumentList& list) {
    LastTabs tabs;
    for (const DocumentId id : order) {
        const DocumentRecord* record = list.find(id);
        if (record == nullptr || record->path.empty()) {
            continue;
        }
        if (active_id.has_value() && *active_id == id) {
            tabs.active = tabs.paths.size();
        }
        tabs.paths.push_back(record->path);
    }
    return tabs;
}

std::vector<DocumentId> order_at_quit(const std::vector<DocumentId>& started,
                                      const std::vector<DocumentId>& now) {
    std::vector<DocumentId> order = started;
    auto place = order.begin(); // one past the tab before, in `order`
    for (const DocumentId id : now) {
        const auto known = std::find(order.begin(), order.end(), id);
        place = known == order.end() ? order.insert(place, id) + 1 : known + 1;
    }
    return order;
}

void keep_waiting_tab(LastTabs& tabs, const std::vector<std::string>& batch,
                      const std::string& path) {
    if (std::find(tabs.paths.begin(), tabs.paths.end(), path) != tabs.paths.end()) {
        return;
    }
    const std::size_t place = batch_place(tabs.paths, batch, path);
    if (!tabs.paths.empty() && place <= tabs.active) {
        ++tabs.active;
    }
    tabs.paths.insert(tabs.paths.begin() + static_cast<std::ptrdiff_t>(place), path);
}

void make_active(LastTabs& tabs, const std::string& path) {
    const auto found = std::find(tabs.paths.begin(), tabs.paths.end(), path);
    if (found != tabs.paths.end()) {
        tabs.active = static_cast<std::size_t>(found - tabs.paths.begin());
    }
}

LastTabs after_stored_tabs(const LastTabs& stored, const LastTabs& tabs) {
    LastTabs all = stored;
    for (const std::string& path : tabs.paths) {
        if (std::find(all.paths.begin(), all.paths.end(), path) == all.paths.end()) {
            all.paths.push_back(path);
        }
    }
    return all;
}

LastTabs load_last_tabs(const SettingsFile& file, const char* group) {
    LastTabs tabs;
    const std::vector<std::string> lines = split_lines(file.get_string(group, kStateTabs, ""));
    const int active_line = file.get_int(group, kStateActive, 0);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::optional<std::string> path = path_of_uri(lines[i]);
        if (!path.has_value()) {
            continue;
        }
        if (active_line >= 0 && static_cast<std::size_t>(active_line) == i) {
            tabs.active = tabs.paths.size();
        }
        tabs.paths.push_back(*path);
    }
    return tabs;
}

void store_last_tabs(const LastTabs& tabs, SettingsFile& file, const char* group) {
    std::string text;
    std::size_t active = 0;
    std::size_t written = 0;
    for (std::size_t i = 0; i < tabs.paths.size(); ++i) {
        const std::optional<std::string> uri = uri_of_path(tabs.paths[i]);
        if (!uri.has_value()) {
            continue;
        }
        if (i == tabs.active) {
            active = written;
        }
        if (written > 0) {
            text.push_back('\n');
        }
        text += *uri;
        ++written;
    }
    file.set_string(group, kStateTabs, text);
    file.set_int(group, kStateActive, static_cast<int>(active));
}

} // namespace vermilion
