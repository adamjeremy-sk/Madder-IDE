// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// File > Open Recent: the entries in the menu's section (GIO only, no widget).

#pragma once

#include <gio/gio.h>

#include <vector>

#include "core/recent_files.h"
#include "core/translate.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

// The id of the section in menus.ui that holds the entries (the builder gives it as a GMenu).
inline constexpr const char* kRecentSectionId = "recent-files";

// The action of an entry; its target is the file's URI (a string).
inline constexpr const char* kOpenRecentAction = "win.open-recent";

// The line of an empty list, and its action, which is never enabled (an item without an action
// would be drawn as active).
inline constexpr const char* kNoRecentLabel = tr_later("No recent files");
inline constexpr const char* kNoRecentAction = "win.no-recent-files";

class RecentMenu {
public:
    // `section` is the section of menus.ui, or null (then show() does nothing). The menu takes a
    // reference of its own.
    explicit RecentMenu(GMenu* section);

    // Empties the section, then fills it: one item per entry in their order, its label the entry's
    // label as it is and its action kOpenRecentAction with the entry's URI as target; with no
    // entry, the one item kNoRecentLabel with the action kNoRecentAction and no target. A menu
    // that is open shows the change at once.
    void show(const std::vector<RecentEntry>& entries);

    // The section (borrowed), or null.
    GMenu* section() const { return section_.get(); }

private:
    gtkx::ObjectPtr<GMenu> section_;
};

} // namespace vermilion::ui
