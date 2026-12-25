// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of File > Open Recent's entries in the menu's section (GIO only, no display needed).

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/recent_files.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/recent_menu.h"

namespace {

using vermilion::RecentEntry;
using vermilion::gtkx::ObjectPtr;
using vermilion::ui::RecentMenu;

ObjectPtr<GMenu> new_section() {
    return ObjectPtr<GMenu>::adopt(g_menu_new());
}

int count(GMenu* section) {
    return g_menu_model_get_n_items(G_MENU_MODEL(section));
}

// The string attribute `name` of item `index`, or "(none)" when the item has none.
std::string attribute(GMenu* section, int index, const char* name) {
    GVariant* value = g_menu_model_get_item_attribute_value(G_MENU_MODEL(section), index, name,
                                                            G_VARIANT_TYPE_STRING);
    if (value == nullptr) {
        return "(none)";
    }
    std::string text = g_variant_get_string(value, nullptr);
    g_variant_unref(value);
    return text;
}

// The type of item `index`'s target, or "(none)" when the item has none.
std::string target_type(GMenu* section, int index) {
    GVariant* value = g_menu_model_get_item_attribute_value(G_MENU_MODEL(section), index,
                                                            G_MENU_ATTRIBUTE_TARGET, nullptr);
    if (value == nullptr) {
        return "(none)";
    }
    std::string type = g_variant_get_type_string(value);
    g_variant_unref(value);
    return type;
}

std::vector<RecentEntry> three_entries() {
    return {{"notes.txt", "file:///home/me/notes.txt"},
            {"main.cpp", "file:///home/me/src/main.cpp"},
            {"todo", "file:///tmp/todo"}};
}

} // namespace

TEST(RecentMenu, EmptyListShowsTheEmptyLine) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    menu.show({});
    ASSERT_EQ(count(section.get()), 1);
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_LABEL), "No recent files");
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_ACTION), "win.no-recent-files");
}

TEST(RecentMenu, EmptyLineHasNoTarget) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    menu.show({});
    ASSERT_EQ(count(section.get()), 1);
    EXPECT_EQ(target_type(section.get(), 0), "(none)");
}

TEST(RecentMenu, EntriesInTheirOrder) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    menu.show(three_entries());
    ASSERT_EQ(count(section.get()), 3);
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_LABEL), "notes.txt");
    EXPECT_EQ(attribute(section.get(), 1, G_MENU_ATTRIBUTE_LABEL), "main.cpp");
    EXPECT_EQ(attribute(section.get(), 2, G_MENU_ATTRIBUTE_LABEL), "todo");
}

TEST(RecentMenu, EntryCarriesItsUriAsAString) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    menu.show(three_entries());
    ASSERT_EQ(count(section.get()), 3);
    for (int index = 0; index < 3; ++index) {
        SCOPED_TRACE(index);
        EXPECT_EQ(attribute(section.get(), index, G_MENU_ATTRIBUTE_ACTION), "win.open-recent");
        EXPECT_EQ(target_type(section.get(), index), "s");
    }
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_TARGET), "file:///home/me/notes.txt");
    EXPECT_EQ(attribute(section.get(), 1, G_MENU_ATTRIBUTE_TARGET), "file:///home/me/src/main.cpp");
    EXPECT_EQ(attribute(section.get(), 2, G_MENU_ATTRIBUTE_TARGET), "file:///tmp/todo");
}

// The doubled underscores of recent_entries() reach the menu as they are.
TEST(RecentMenu, LabelIsShownAsGiven) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    menu.show({{"my__file.txt", "file:///home/me/my_file.txt"}});
    ASSERT_EQ(count(section.get()), 1);
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_LABEL), "my__file.txt");
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_TARGET), "file:///home/me/my_file.txt");
}

TEST(RecentMenu, ShowReplacesTheEntries) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    menu.show(three_entries());
    menu.show({{"one.txt", "file:///one.txt"}});
    ASSERT_EQ(count(section.get()), 1);
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_LABEL), "one.txt");
    menu.show({});
    ASSERT_EQ(count(section.get()), 1);
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_LABEL), "No recent files");
    menu.show(three_entries());
    ASSERT_EQ(count(section.get()), 3);
    EXPECT_EQ(attribute(section.get(), 0, G_MENU_ATTRIBUTE_ACTION), "win.open-recent");
}

TEST(RecentMenu, KeepsItsOwnReference) {
    ObjectPtr<GMenu> section = new_section();
    RecentMenu menu(section.get());
    EXPECT_EQ(menu.section(), section.get());
    section.reset(); // the test's reference goes; the menu's keeps the section
    menu.show(three_entries());
    EXPECT_EQ(count(menu.section()), 3);
}

// GIO logs a critical for a null menu; criticals are made fatal here, so a call that reaches GIO
// with the null section ends the test.
TEST(RecentMenu, NullSectionDoesNothing) {
    const GLogLevelFlags fatal = g_log_set_always_fatal(
        static_cast<GLogLevelFlags>(G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING));
    RecentMenu menu(nullptr);
    menu.show(three_entries());
    menu.show({});
    EXPECT_EQ(menu.section(), nullptr);
    g_log_set_always_fatal(fatal);
}
