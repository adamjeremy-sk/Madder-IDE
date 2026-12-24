// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// File > Open Recent: the entries in the menu's section (GIO only, no widget).

#include "ui/recent_menu.h"
#include "core/translate.h"

namespace vermilion::ui {

RecentMenu::RecentMenu(GMenu* section) : section_(gtkx::ObjectPtr<GMenu>::ref(section)) {}

void RecentMenu::show(const std::vector<RecentEntry>& entries) {
    if (section_.get() == nullptr) {
        return;
    }
    g_menu_remove_all(section_.get());
    if (entries.empty()) {
        auto item = gtkx::ObjectPtr<GMenuItem>::adopt(g_menu_item_new(tr(kNoRecentLabel), nullptr));
        g_menu_item_set_action_and_target_value(item.get(), kNoRecentAction, nullptr);
        g_menu_append_item(section_.get(), item.get());
        return;
    }
    for (const RecentEntry& entry : entries) {
        auto item =
            gtkx::ObjectPtr<GMenuItem>::adopt(g_menu_item_new(entry.label.c_str(), nullptr));
        g_menu_item_set_action_and_target_value(item.get(), kOpenRecentAction,
                                                g_variant_new_string(entry.uri.c_str()));
        g_menu_append_item(section_.get(), item.get());
    }
}

} // namespace vermilion::ui
