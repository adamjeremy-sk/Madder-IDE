// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the last tabs: collected at the quit, written to state.ini and read back.

#include "core/last_tabs.h"

#include <gtest/gtest.h>

#include <glib.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/settings_file.h"
#include "core/text_format.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::collect_last_tabs;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::LastTabs;
using vermilion::load_last_tabs;
using vermilion::SettingsFile;
using vermilion::store_last_tabs;
using vermilion::TextFormat;
using Strings = std::vector<std::string>;

LastTabs tabs_of(const Strings& paths, std::size_t active) {
    LastTabs tabs;
    tabs.paths = paths;
    tabs.active = active;
    return tabs;
}

DocumentId add(DocumentList& list, const std::string& path) {
    return list.add_file(path, path.substr(path.rfind('/') + 1), TextFormat{}, false);
}

// The fixture's file stands in for state.ini (only its path differs).
class LastTabsFile : public SettingsDir {
protected:
    LastTabs read_back(const char* group = "light") const {
        SettingsFile reader(path_);
        reader.load();
        return load_last_tabs(reader, group);
    }

    void store(const LastTabs& tabs, const char* group = "light") const {
        SettingsFile file(path_);
        file.load();
        store_last_tabs(tabs, file, group);
        ASSERT_TRUE(file.save().is_ok());
    }
};

TEST(LastTabsNames, TheApprovedNames) {
    EXPECT_EQ(std::string(vermilion::kStateTabs), std::string("tabs"));
    EXPECT_EQ(std::string(vermilion::kStateActive), std::string("active"));
}

TEST(LastTabsNames, TheStateFileIsInTheStateFolder) {
    EXPECT_EQ(vermilion::default_state_path(),
              std::string(g_get_user_state_dir()) + "/vermilion/state.ini");
}

TEST(LastTabsNames, EqualityLooksAtThePathsAndTheActiveOne) {
    const LastTabs base = tabs_of({"/a", "/b"}, 1);
    EXPECT_TRUE(base == tabs_of({"/a", "/b"}, 1));
    EXPECT_FALSE(base != tabs_of({"/a", "/b"}, 1));
    EXPECT_TRUE(base != tabs_of({"/a", "/b"}, 0));
    EXPECT_TRUE(base != tabs_of({"/b", "/a"}, 1));
    EXPECT_TRUE(base != tabs_of({"/a"}, 1));
}

TEST(CollectLastTabs, TheFilesInTabOrderWithTheActiveOne) {
    DocumentList list;
    const DocumentId a = add(list, "/home/me/a.txt");
    const DocumentId b = add(list, "/home/me/b.txt");
    const DocumentId c = add(list, "/home/me/c.txt");
    const LastTabs tabs = collect_last_tabs({c, a, b}, b, list);
    EXPECT_EQ(tabs.paths, (Strings{"/home/me/c.txt", "/home/me/a.txt", "/home/me/b.txt"}));
    EXPECT_EQ(tabs.active, 2u);
}

TEST(CollectLastTabs, UntitledTabsAreLeftOut) {
    DocumentList list;
    const DocumentId u1 = list.add_untitled();
    const DocumentId a = add(list, "/home/me/a.txt");
    const DocumentId u2 = list.add_untitled();
    const DocumentId b = add(list, "/home/me/b.txt");
    const LastTabs tabs = collect_last_tabs({u1, a, u2, b}, b, list);
    EXPECT_EQ(tabs.paths, (Strings{"/home/me/a.txt", "/home/me/b.txt"}));
    EXPECT_EQ(tabs.active, 1u);
}

TEST(CollectLastTabs, AnActiveTabWithoutAFileGivesTheFirst) {
    DocumentList list;
    const DocumentId a = add(list, "/home/me/a.txt");
    const DocumentId u = list.add_untitled();
    const DocumentId b = add(list, "/home/me/b.txt");
    EXPECT_EQ(collect_last_tabs({a, u, b}, u, list).active, 0u);
    EXPECT_EQ(collect_last_tabs({a, u, b}, std::nullopt, list).active, 0u);
    EXPECT_EQ(collect_last_tabs({a, u, b}, DocumentId{999}, list).active, 0u);
    EXPECT_EQ(collect_last_tabs({a, u, b}, b, list).active, 1u);
}

TEST(CollectLastTabs, ATabSavedDuringTheQuitKeepsItsNewFile) {
    DocumentList list;
    const DocumentId u = list.add_untitled();
    const DocumentId a = add(list, "/home/me/a.txt");
    ASSERT_TRUE(list.set_path(u, "/home/me/new.txt", "new.txt"));
    const LastTabs tabs = collect_last_tabs({u, a}, u, list);
    EXPECT_EQ(tabs.paths, (Strings{"/home/me/new.txt", "/home/me/a.txt"}));
    EXPECT_EQ(tabs.active, 0u);
}

TEST(CollectLastTabs, ATabClosedSinceIsLeftOut) {
    DocumentList list;
    const DocumentId a = add(list, "/home/me/a.txt");
    const DocumentId b = add(list, "/home/me/b.txt");
    const DocumentId c = add(list, "/home/me/c.txt");
    ASSERT_TRUE(list.close(b));
    const LastTabs tabs = collect_last_tabs({a, b, c}, c, list);
    EXPECT_EQ(tabs.paths, (Strings{"/home/me/a.txt", "/home/me/c.txt"}));
    EXPECT_EQ(tabs.active, 1u);
}

// A file on a slow share that comes while a quit asks its questions.
TEST(OrderAtQuit, ATabThatOpenedSinceStandsAfterItsNeighbour) {
    using Ids = std::vector<DocumentId>;
    EXPECT_EQ(vermilion::order_at_quit({1, 2}, {1, 3, 2}), (Ids{1, 3, 2}));
    EXPECT_EQ(vermilion::order_at_quit({1, 2}, {3, 1, 2, 4, 5}), (Ids{3, 1, 2, 4, 5}));
    EXPECT_EQ(vermilion::order_at_quit({1, 2, 6}, {1, 3, 6}), (Ids{1, 3, 2, 6})) << "2 is closed";
    EXPECT_EQ(vermilion::order_at_quit({}, {4}), (Ids{4}));
    EXPECT_EQ(vermilion::order_at_quit({1, 2}, {}), (Ids{1, 2}));
}

TEST(MakeActive, ThePathThatIsThere) {
    LastTabs tabs = tabs_of({"/a", "/b", "/c"}, 0);
    vermilion::make_active(tabs, "/c");
    EXPECT_EQ(tabs.active, 2u);
    vermilion::make_active(tabs, "/other");
    EXPECT_EQ(tabs.active, 2u);
}

// A quit before the tabs were reopened keeps them.
TEST(AfterStoredTabs, TheStoredOnesStayWithTheirActiveTab) {
    const LastTabs stored = tabs_of({"/a", "/b"}, 1);
    EXPECT_TRUE(after_stored_tabs(stored, tabs_of({}, 0)) == stored);
    EXPECT_TRUE(after_stored_tabs(stored, tabs_of({"/x", "/a"}, 0)) ==
                tabs_of({"/a", "/b", "/x"}, 1));
}

TEST(CollectLastTabs, NoTabsGiveAnEmptyList) {
    DocumentList list;
    add(list, "/home/me/a.txt");
    EXPECT_TRUE(collect_last_tabs({}, std::nullopt, list) == LastTabs{});
}

TEST_F(LastTabsFile, AMissingFileGivesNoTabs) {
    EXPECT_TRUE(read_back() == LastTabs{});
}

TEST_F(LastTabsFile, TabsRoundTripInOrderWithTheActiveOne) {
    const LastTabs tabs = tabs_of({"/home/me/a.txt", "/home/me/b.txt", "/home/me/c.txt"}, 1);
    store(tabs);
    EXPECT_TRUE(read_back() == tabs);
}

TEST_F(LastTabsFile, TheFileHoldsOneUriPerLine) {
    store(tabs_of({"/home/me/a.txt", "/home/me/b.txt"}, 1));
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[light]"));
    EXPECT_TRUE(contains(written, "tabs=file:///home/me/a.txt\\nfile:///home/me/b.txt\n"));
    EXPECT_TRUE(contains(written, "active=1"));
}

TEST_F(LastTabsFile, PathsThatAreNotPlainTextRoundTrip) {
    const LastTabs tabs =
        tabs_of({"/tmp/caf\xe9.txt", "/tmp/a b#c%d?e.txt", "/tmp/line\nbreak"}, 2);
    store(tabs);
    EXPECT_TRUE(read_back() == tabs);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "file:///tmp/caf%E9.txt"));
    EXPECT_TRUE(contains(written, "file:///tmp/a%20b%23c%25d%3Fe.txt"));
    EXPECT_TRUE(contains(written, "file:///tmp/line%0Abreak"));
}

TEST_F(LastTabsFile, AnEmptyListIsWritten) {
    store(tabs_of({"/home/me/a.txt"}, 0));
    store(LastTabs{});
    const std::string written = text();
    EXPECT_TRUE(contains(written, "tabs=\n"));
    EXPECT_TRUE(contains(written, "active=0"));
    EXPECT_TRUE(read_back() == LastTabs{});
}

TEST_F(LastTabsFile, StoringReplacesTheOldList) {
    store(tabs_of({"/home/me/a.txt", "/home/me/b.txt", "/home/me/c.txt"}, 2));
    store(tabs_of({"/home/me/d.txt"}, 0));
    EXPECT_TRUE(read_back() == tabs_of({"/home/me/d.txt"}, 0));
}

TEST_F(LastTabsFile, LinesThatAreNotLocalFileUrisAreDropped) {
    put("[light]\ntabs=file:///a.txt\\nhttp://x/y\\n\\nrelative.txt\\nfile://host/c.txt\\n"
        "file:///b.txt\nactive=5\n");
    EXPECT_TRUE(read_back() == tabs_of({"/a.txt", "/b.txt"}, 1));
}

TEST_F(LastTabsFile, AnActiveLineThatWasDroppedGivesTheFirst) {
    for (const char* active : {"1", "2", "3", "4"}) {
        put(std::string("[light]\ntabs=file:///a.txt\\nhttp://x/y\\n\\nrelative.txt\\n"
                        "file://host/c.txt\\nfile:///b.txt\nactive=") +
            active + "\n");
        EXPECT_TRUE(read_back() == tabs_of({"/a.txt", "/b.txt"}, 0)) << active;
    }
}

TEST_F(LastTabsFile, AnActivePlaceThatCannotBeUsedGivesTheFirst) {
    for (const char* line : {"", "active=-1\n", "active=2\n", "active=abc\n", "active=1.5\n"}) {
        put(std::string("[light]\ntabs=file:///a.txt\\nfile:///b.txt\n") + line);
        EXPECT_TRUE(read_back() == tabs_of({"/a.txt", "/b.txt"}, 0)) << line;
    }
}

TEST_F(LastTabsFile, APathWithoutAUriIsLeftOut) {
    store(tabs_of({"/home/me/a.txt", "relative.txt", "/home/me/c.txt"}, 2));
    EXPECT_TRUE(read_back() == tabs_of({"/home/me/a.txt", "/home/me/c.txt"}, 1));
    store(tabs_of({"/home/me/a.txt", "relative.txt", "/home/me/c.txt"}, 1));
    EXPECT_TRUE(read_back() == tabs_of({"/home/me/a.txt", "/home/me/c.txt"}, 0));
}

TEST_F(LastTabsFile, AnActivePlaceOutOfRangeIsStoredAsTheFirst) {
    store(tabs_of({"/home/me/a.txt", "/home/me/b.txt"}, 5));
    EXPECT_TRUE(contains(text(), "active=0"));
}

TEST_F(LastTabsFile, EachProgramHasItsOwnGroup) {
    store(tabs_of({"/home/me/a.txt", "/home/me/b.txt"}, 1), "light");
    store(tabs_of({"/home/me/c.txt"}, 0), "ide");
    store(tabs_of({"/home/me/d.txt"}, 0), "light");
    EXPECT_TRUE(read_back("light") == tabs_of({"/home/me/d.txt"}, 0));
    EXPECT_TRUE(read_back("ide") == tabs_of({"/home/me/c.txt"}, 0));
}

TEST_F(LastTabsFile, OtherKeysAndGroupsSurvive) {
    put("[light]\nfuture=1\n[other]\nkept=yes\n");
    store(tabs_of({"/home/me/a.txt"}, 0));
    const std::string written = text();
    EXPECT_TRUE(contains(written, "future=1"));
    EXPECT_TRUE(contains(written, "kept=yes"));
    EXPECT_TRUE(read_back() == tabs_of({"/home/me/a.txt"}, 0));
}

TEST_F(LastTabsFile, ADamagedFileGivesNoTabs) {
    put("this is not [ a key file\ntabs=file:///a.txt\n");
    EXPECT_TRUE(read_back() == LastTabs{});
}

} // namespace
