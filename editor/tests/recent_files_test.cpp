// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the recent files: the list, its key in state.ini, the menu entries and the messages.

#include "core/recent_files.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/last_tabs.h"
#include "core/open_arguments.h"
#include "core/settings_file.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::load_recent;
using vermilion::PathKind;
using vermilion::recent_entries;
using vermilion::recent_gone_message;
using vermilion::recent_path;
using vermilion::RecentEntry;
using vermilion::RecentFiles;
using vermilion::SettingsFile;
using vermilion::store_recent;
using Strings = std::vector<std::string>;

const Strings kSeven = {"/f/1.txt", "/f/2.txt", "/f/3.txt", "/f/4.txt",
                        "/f/5.txt", "/f/6.txt", "/f/7.txt"};

// Adds the paths in this order, so the last one ends on top.
RecentFiles added(const Strings& paths) {
    RecentFiles list;
    for (const std::string& path : paths) {
        list.add(path);
    }
    return list;
}

Strings labels(const std::vector<RecentEntry>& entries) {
    Strings out;
    for (const RecentEntry& entry : entries) {
        out.push_back(entry.label);
    }
    return out;
}

Strings uris(const std::vector<RecentEntry>& entries) {
    Strings out;
    for (const RecentEntry& entry : entries) {
        out.push_back(entry.uri);
    }
    return out;
}

// The fixture's file stands in for state.ini (only its path differs).
class RecentFilesFile : public SettingsDir {
protected:
    RecentFiles read_back(const char* group = "light") const {
        SettingsFile reader(path_);
        reader.load();
        return load_recent(reader, group);
    }

    void store(const RecentFiles& list, const char* group = "light") const {
        SettingsFile file(path_);
        file.load();
        store_recent(list, file, group);
        ASSERT_TRUE(file.save().is_ok());
    }
};

TEST(RecentFilesNames, TheApprovedNames) {
    EXPECT_EQ(std::string(vermilion::kStateRecent), std::string("recent"));
    EXPECT_EQ(vermilion::kRecentLimit, 6u);
}

TEST(RecentFilesList, AFreshListIsEmpty) {
    const RecentFiles list;
    EXPECT_TRUE(list.empty());
    EXPECT_TRUE(list.paths().empty());
}

TEST(RecentFilesList, TheNewestIsOnTop) {
    RecentFiles list;
    EXPECT_TRUE(list.add("/a"));
    EXPECT_TRUE(list.add("/b"));
    EXPECT_TRUE(list.add("/c"));
    EXPECT_EQ(list.paths(), (Strings{"/c", "/b", "/a"}));
    EXPECT_FALSE(list.empty());
}

TEST(RecentFilesList, AFileAddedAgainMovesToTheTop) {
    RecentFiles list = added({"/a", "/b", "/c"});
    EXPECT_TRUE(list.add("/a"));
    EXPECT_EQ(list.paths(), (Strings{"/a", "/c", "/b"}));
    EXPECT_TRUE(list.add("/c"));
    EXPECT_EQ(list.paths(), (Strings{"/c", "/a", "/b"}));
}

TEST(RecentFilesList, TheTopFileAddedAgainChangesNothing) {
    RecentFiles list = added({"/a", "/b"});
    EXPECT_FALSE(list.add("/b"));
    EXPECT_EQ(list.paths(), (Strings{"/b", "/a"}));
}

TEST(RecentFilesList, TheListKeepsSix) {
    const RecentFiles list = added(kSeven);
    EXPECT_EQ(list.paths(),
              (Strings{"/f/7.txt", "/f/6.txt", "/f/5.txt", "/f/4.txt", "/f/3.txt", "/f/2.txt"}));
}

TEST(RecentFilesList, AFullListTakesAnOldFileBackWithoutLosingOne) {
    RecentFiles list =
        added({"/f/1.txt", "/f/2.txt", "/f/3.txt", "/f/4.txt", "/f/5.txt", "/f/6.txt"});
    EXPECT_TRUE(list.add("/f/1.txt"));
    EXPECT_EQ(list.paths(),
              (Strings{"/f/1.txt", "/f/6.txt", "/f/5.txt", "/f/4.txt", "/f/3.txt", "/f/2.txt"}));
}

TEST(RecentFilesList, AnEmptyPathIsNotAdded) {
    RecentFiles list = added({"/a"});
    EXPECT_FALSE(list.add(""));
    EXPECT_EQ(list.paths(), (Strings{"/a"}));
    RecentFiles none;
    EXPECT_FALSE(none.add(""));
    EXPECT_TRUE(none.empty());
}

TEST(RecentFilesList, PathsAreComparedAsWritten) {
    const RecentFiles list = added({"/a/x.txt", "/a/./x.txt", "/a//x.txt"});
    EXPECT_EQ(list.paths(), (Strings{"/a//x.txt", "/a/./x.txt", "/a/x.txt"}));
}

TEST(RecentFilesList, RemoveTakesOneFileOut) {
    RecentFiles list = added({"/a", "/b", "/c"});
    EXPECT_TRUE(list.remove("/b"));
    EXPECT_EQ(list.paths(), (Strings{"/c", "/a"}));
    EXPECT_FALSE(list.remove("/b"));
    EXPECT_FALSE(list.remove(""));
    EXPECT_EQ(list.paths(), (Strings{"/c", "/a"}));
}

TEST(RecentFilesList, ClearEmptiesTheList) {
    RecentFiles list(Strings{"/b", "/a"});
    EXPECT_TRUE(list.clear());
    EXPECT_TRUE(list.empty());
    EXPECT_FALSE(list.clear());
}

TEST(RecentFilesList, TheConstructorKeepsTheOrderWithoutRepeatsOrEmptyPaths) {
    const RecentFiles list(Strings{"/a", "", "/b", "/a", "/c", "/b"});
    EXPECT_EQ(list.paths(), (Strings{"/a", "/b", "/c"}));
}

TEST(RecentFilesList, TheConstructorKeepsTheFirstSix) {
    const RecentFiles list(kSeven);
    EXPECT_EQ(list.paths(),
              (Strings{"/f/1.txt", "/f/2.txt", "/f/3.txt", "/f/4.txt", "/f/5.txt", "/f/6.txt"}));
    const RecentFiles repeats(Strings{"/f/1.txt", "/f/1.txt", "/f/2.txt", "/f/3.txt", "/f/4.txt",
                                      "/f/5.txt", "/f/6.txt"});
    EXPECT_EQ(repeats.paths().size(), 6u);
    EXPECT_EQ(repeats.paths().back(), std::string("/f/6.txt"));
}

TEST(RecentFilesList, EqualityLooksAtThePathsInOrder) {
    const RecentFiles base(Strings{"/a", "/b"});
    EXPECT_TRUE(base == RecentFiles(Strings{"/a", "/b"}));
    EXPECT_FALSE(base != RecentFiles(Strings{"/a", "/b"}));
    EXPECT_TRUE(base != RecentFiles(Strings{"/b", "/a"}));
    EXPECT_TRUE(base != RecentFiles(Strings{"/a"}));
    EXPECT_TRUE(RecentFiles() == RecentFiles(Strings{}));
}

TEST_F(RecentFilesFile, AMissingFileGivesAnEmptyList) {
    EXPECT_TRUE(read_back() == RecentFiles());
}

TEST_F(RecentFilesFile, TheListRoundTripsNewestFirst) {
    const RecentFiles list = added({"/home/me/a.txt", "/home/me/b.txt", "/home/me/c.txt"});
    store(list);
    EXPECT_TRUE(read_back() == list);
    EXPECT_EQ(read_back().paths().front(), std::string("/home/me/c.txt"));
}

TEST_F(RecentFilesFile, TheFileHoldsOneUriPerLine) {
    store(RecentFiles(Strings{"/home/me/b.txt", "/home/me/a.txt"}));
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[light]"));
    EXPECT_TRUE(contains(written, "recent=file:///home/me/b.txt\\nfile:///home/me/a.txt\n"));
}

TEST_F(RecentFilesFile, PathsThatAreNotPlainTextRoundTrip) {
    const RecentFiles list(
        Strings{"/tmp/caf\xe9.txt", "/tmp/a b#c%d?e.txt", "/tmp/line\nbreak", "/tmp/my_file.txt"});
    store(list);
    EXPECT_TRUE(read_back() == list);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "file:///tmp/caf%E9.txt"));
    EXPECT_TRUE(contains(written, "file:///tmp/a%20b%23c%25d%3Fe.txt"));
    EXPECT_TRUE(contains(written, "file:///tmp/line%0Abreak"));
}

TEST_F(RecentFilesFile, AnEmptyListIsWritten) {
    store(RecentFiles(Strings{"/home/me/a.txt"}));
    store(RecentFiles());
    EXPECT_TRUE(contains(text(), "recent=\n"));
    EXPECT_TRUE(read_back() == RecentFiles());
}

TEST_F(RecentFilesFile, StoringReplacesTheOldList) {
    store(RecentFiles(Strings{"/home/me/a.txt", "/home/me/b.txt", "/home/me/c.txt"}));
    store(RecentFiles(Strings{"/home/me/d.txt"}));
    EXPECT_TRUE(read_back() == RecentFiles(Strings{"/home/me/d.txt"}));
}

TEST_F(RecentFilesFile, LinesThatAreNotLocalFileUrisAreDropped) {
    put("[light]\nrecent=file:///a.txt\\nhttp://x/y\\n\\nrelative.txt\\nfile://host/c.txt\\n"
        "file:///b.txt\n");
    EXPECT_TRUE(read_back() == RecentFiles(Strings{"/a.txt", "/b.txt"}));
}

TEST_F(RecentFilesFile, RepeatsAreDroppedAndSixAreKept) {
    put("[light]\nrecent=file:///1\\nfile:///2\\nfile:///1\\nfile:///3\\nfile:///4\\n"
        "file:///5\\nfile:///6\\nfile:///7\n");
    EXPECT_TRUE(read_back() == RecentFiles(Strings{"/1", "/2", "/3", "/4", "/5", "/6"}));
}

TEST_F(RecentFilesFile, APathWithoutAUriIsLeftOut) {
    store(RecentFiles(Strings{"/home/me/a.txt", "relative.txt", "/home/me/c.txt"}));
    EXPECT_TRUE(read_back() == RecentFiles(Strings{"/home/me/a.txt", "/home/me/c.txt"}));
    EXPECT_FALSE(contains(text(), "relative"));
}

TEST_F(RecentFilesFile, TheTabsOfTheLastQuitStay) {
    put("[light]\ntabs=file:///t1.txt\\nfile:///t2.txt\nactive=1\n");
    store(RecentFiles(Strings{"/home/me/a.txt"}));
    SettingsFile reader(path_);
    reader.load();
    const vermilion::LastTabs tabs = vermilion::load_last_tabs(reader, "light");
    EXPECT_EQ(tabs.paths, (Strings{"/t1.txt", "/t2.txt"}));
    EXPECT_EQ(tabs.active, 1u);
    EXPECT_TRUE(load_recent(reader, "light") == RecentFiles(Strings{"/home/me/a.txt"}));
}

TEST_F(RecentFilesFile, EachProgramHasItsOwnGroup) {
    store(RecentFiles(Strings{"/home/me/a.txt", "/home/me/b.txt"}), "light");
    store(RecentFiles(Strings{"/home/me/c.txt"}), "ide");
    store(RecentFiles(Strings{"/home/me/d.txt"}), "light");
    EXPECT_TRUE(read_back("light") == RecentFiles(Strings{"/home/me/d.txt"}));
    EXPECT_TRUE(read_back("ide") == RecentFiles(Strings{"/home/me/c.txt"}));
}

TEST_F(RecentFilesFile, OtherKeysAndGroupsSurvive) {
    put("[light]\nfuture=1\n[other]\nkept=yes\n");
    store(RecentFiles(Strings{"/home/me/a.txt"}));
    const std::string written = text();
    EXPECT_TRUE(contains(written, "future=1"));
    EXPECT_TRUE(contains(written, "kept=yes"));
}

TEST_F(RecentFilesFile, ADamagedFileGivesAnEmptyList) {
    put("this is not [ a key file\nrecent=file:///a.txt\n");
    EXPECT_TRUE(read_back() == RecentFiles());
}

TEST(RecentEntries, OneEntryPerFileInTheListsOrder) {
    const std::vector<RecentEntry> entries =
        recent_entries(added({"/home/me/a.txt", "/home/me/docs/b.md"}));
    EXPECT_EQ(labels(entries), (Strings{"b.md", "a.txt"}));
    EXPECT_EQ(uris(entries), (Strings{"file:///home/me/docs/b.md", "file:///home/me/a.txt"}));
}

TEST(RecentEntries, AnEmptyListHasNoEntries) {
    EXPECT_TRUE(recent_entries(RecentFiles()).empty());
}

TEST(RecentEntries, EveryUnderscoreIsDoubled) {
    const std::vector<RecentEntry> entries =
        recent_entries(RecentFiles(Strings{"/t/my_file.txt", "/t/a__b", "/t/_x_", "/t_dir/plain"}));
    EXPECT_EQ(labels(entries), (Strings{"my__file.txt", "a____b", "__x__", "plain"}));
    EXPECT_EQ(entries[0].uri, std::string("file:///t/my_file.txt"));
}

TEST(RecentEntries, TheSameNameInTwoFoldersGivesTheSameLabel) {
    const std::vector<RecentEntry> entries =
        recent_entries(RecentFiles(Strings{"/one/notes.txt", "/two/notes.txt"}));
    EXPECT_EQ(labels(entries), (Strings{"notes.txt", "notes.txt"}));
    EXPECT_NE(entries[0].uri, entries[1].uri);
}

TEST(RecentEntries, ANameThatIsNotUtf8ShowsAsItsTabShowsIt) {
    const std::vector<RecentEntry> entries = recent_entries(RecentFiles(Strings{"/t/caf\xe9.txt"}));
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].label, std::string("caf\xef\xbf\xbd.txt"));
    EXPECT_EQ(entries[0].uri, std::string("file:///t/caf%E9.txt"));
}

TEST(RecentEntries, APathWithoutAUriHasNoEntry) {
    const std::vector<RecentEntry> entries =
        recent_entries(RecentFiles(Strings{"/t/a.txt", "relative.txt", "/t/b.txt"}));
    EXPECT_EQ(labels(entries), (Strings{"a.txt", "b.txt"}));
}

TEST(RecentPath, ALocalFileUriGivesItsPath) {
    EXPECT_EQ(recent_path("file:///home/me/a.txt"), std::optional<std::string>("/home/me/a.txt"));
    EXPECT_EQ(recent_path("file:///tmp/a%20b%23c"), std::optional<std::string>("/tmp/a b#c"));
    EXPECT_EQ(recent_path("file:///tmp/caf%E9.txt"),
              std::optional<std::string>("/tmp/caf\xe9.txt"));
}

TEST(RecentPath, OtherTextsGiveNothing) {
    for (const char* text : {"http://x/y.txt", "file://host/tmp/a.txt", "file://localhost/tmp/a",
                             "relative.txt", "/tmp/a.txt", ""}) {
        EXPECT_FALSE(recent_path(text).has_value()) << text;
    }
}

TEST(RecentPath, EveryEntryLeadsBackToItsFile) {
    const RecentFiles list(Strings{"/t/my_file.txt", "/t/caf\xe9.txt", "/t/a b#%?.txt"});
    const std::vector<RecentEntry> entries = recent_entries(list);
    ASSERT_EQ(entries.size(), 3u);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        EXPECT_EQ(recent_path(entries[i].uri), std::optional<std::string>(list.paths()[i])) << i;
    }
}

TEST(RecentMessages, AGoneFileIsNamedByItsFullPath) {
    EXPECT_EQ(recent_gone_message("/home/me/notes.txt", PathKind::Missing),
              std::string("/home/me/notes.txt does not exist"));
    EXPECT_EQ(recent_gone_message("/home/me/old", PathKind::Directory),
              std::string("/home/me/old is a directory, not a file"));
    EXPECT_EQ(recent_gone_message("/home/me/pipe", PathKind::Other),
              std::string("/home/me/pipe is not a regular file"));
    EXPECT_EQ(recent_gone_message("/home/me/notes.txt", PathKind::File), std::string());
}

TEST(RecentMessages, APathThatIsNotUtf8IsShownReadably) {
    EXPECT_EQ(recent_gone_message("/t/caf\xe9.txt", PathKind::Missing),
              std::string("/t/caf\xef\xbf\xbd.txt does not exist"));
}

TEST(RecentMessages, AFailedWriteSaysWhy) {
    EXPECT_EQ(vermilion::recent_write_failed_message("Permission denied"),
              std::string("Could not keep the recent files: Permission denied"));
}

} // namespace
