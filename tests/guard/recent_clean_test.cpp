// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the recently used files list cleaned of the drive's files in a temporary
// XDG_DATA_HOME: its items under the prefix removed, the others kept, a list with none left byte
// for byte, and lists that are not regular files of a sane size passed over.

#include "apps/vermilion-guard/recent_clean.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <future>
#include <string>
#include <utility>
#include <vector>

#include "trace_fixture.h"

namespace {

using vermilion::clean_recent_files;

const std::string kDrive = "file:///run/media/u/0f3a7c1e/";
const std::vector<std::string> kPrefixes = {kDrive};
const std::string kList = "data/recently-used.xbel";

// A list as GTK writes it, one item for each of `uris`, each opened once by gedit.
std::string list_of(const std::vector<std::string>& uris) {
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\"\n"
                       "      xmlns:bookmark=\"http://www.freedesktop.org/standards/"
                       "desktop-bookmarks\"\n"
                       "      xmlns:mime=\"http://www.freedesktop.org/standards/"
                       "shared-mime-info\"\n>\n";
    const std::string time = "\"2026-12-19T10:00:00.000000Z\"";
    for (const std::string& uri : uris) {
        text += "  <bookmark href=\"" + uri + "\" added=" + time + " modified=" + time +
                " visited=" + time +
                ">\n    <info>\n      <metadata owner=\"http://"
                "freedesktop.org\">\n        <mime:mime-type type=\"text/plain\"/>\n"
                "        <bookmark:applications>\n          <bookmark:application "
                "name=\"gedit\" exec=\"&apos;gedit %u&apos;\" modified=" +
                time +
                " count=\"1\"/>\n        </bookmark:applications>\n"
                "      </metadata>\n    </info>\n  </bookmark>\n";
    }
    return text + "</xbel>\n";
}

class RecentClean : public guard_test::TraceTest {
protected:
    // The URIs of the list at `name`, as GLib reads them.
    std::vector<std::string> uris_in(const std::string& name) const {
        g_autoptr(GBookmarkFile) list = g_bookmark_file_new();
        EXPECT_TRUE(g_bookmark_file_load_from_file(list, at(name).c_str(), nullptr));
        g_auto(GStrv) uris = g_bookmark_file_get_uris(list, nullptr);
        std::vector<std::string> found;
        for (char** uri = uris; uri != nullptr && *uri != nullptr; ++uri) {
            found.emplace_back(*uri);
            EXPECT_TRUE(g_bookmark_file_has_application(list, *uri, "gedit", nullptr)) << *uri;
        }
        return found;
    }

    vermilion::Result<int> clean() const {
        return clean_recent_files(at("data"), kPrefixes, root_);
    }
};

TEST_F(RecentClean, RemovesTheDrivesItemsAndKeepsTheRest) {
    make_file(kList, list_of({kDrive + "a.txt", "file:///home/u/c.txt", kDrive + "src/b.cpp",
                              "file:///run/media/u/0f3a7c1e", "file:///run/media/u/0f3a7c1eb/d"}));
    ::chmod(at(kList).c_str(), 0644);
    const ino_t before = inode_of(kList);
    const vermilion::Result<int> removed = clean();
    ASSERT_TRUE(removed) << removed.error().message;
    EXPECT_EQ(removed.value(), 3);
    EXPECT_EQ(uris_in(kList), (std::vector<std::string>{"file:///home/u/c.txt",
                                                        "file:///run/media/u/0f3a7c1eb/d"}));
    EXPECT_NE(inode_of(kList), before);
    EXPECT_EQ(mode_of(kList), 0600u);
    EXPECT_EQ(clean().value(), 0);
}

TEST_F(RecentClean, AListWithNoneOfTheDrivesFilesIsLeftByteForByte) {
    const std::string text = list_of({"file:///home/u/c.txt", "file:///media/u/0f3a7c1e/a"});
    make_file(kList, text);
    ::chmod(at(kList).c_str(), 0644);
    const ino_t before = inode_of(kList);
    EXPECT_EQ(clean().value(), 0);
    EXPECT_EQ(bytes_of(kList), text);
    EXPECT_EQ(inode_of(kList), before);
    EXPECT_EQ(mode_of(kList), 0644u);
    EXPECT_EQ(clean_recent_files(at("data"), {}, root_).value(), 0);
    EXPECT_EQ(clean_recent_files(at("data"), {""}, root_).value(), 0);
    EXPECT_EQ(bytes_of(kList), text);
}

TEST_F(RecentClean, ListsThatAreNotRegularFilesOfASaneSizeArePassedOver) {
    const std::string text = list_of({kDrive + "a.txt"});
    EXPECT_EQ(clean().value(), 0); // no data folder
    make_file("elsewhere.xbel", text);
    make_link(kList, at("elsewhere.xbel"));
    EXPECT_EQ(clean().value(), 0);
    EXPECT_EQ(bytes_of("elsewhere.xbel"), text);
    ASSERT_EQ(::unlink(at(kList).c_str()), 0);
    ASSERT_EQ(::mkfifo(at(kList).c_str(), 0600), 0);
    EXPECT_EQ(clean().value(), 0);
    ASSERT_EQ(::unlink(at(kList).c_str()), 0);
    make_folder(kList);
    EXPECT_EQ(clean().value(), 0);
    ASSERT_EQ(::rmdir(at(kList).c_str()), 0);
    make_file(kList, "");
    EXPECT_EQ(clean().value(), 0);
    make_file(kList, text + std::string(vermilion::kLargestRecentFiles - text.size() + 1, ' '));
    EXPECT_EQ(clean().value(), 0);
    make_file(kList, text + std::string(vermilion::kLargestRecentFiles - text.size(), ' '));
    EXPECT_EQ(clean().value(), 1);
}

// A cleaning whose look at an item's links never ends (a recently used file on a mount in the home
// that does not answer) holds no other cleaning of the list, and neither puts back what the other
// removed (R3-5).
TEST_F(RecentClean, ALookThatDoesNotAnswerHoldsNoOtherCleaning) {
    const std::string slow = kDrive + "a.txt";
    const std::string other = "file:///run/media/u/1a2b3c4d/b.txt";
    make_file(kList, list_of({slow, other, "file:///home/u/c.txt"}));
    std::promise<void> asked;
    std::promise<void> answer;
    std::future<int> waits = std::async(std::launch::async, [&] {
        bool first = true;
        return clean_recent_files(at("data"),
                                  [&](const std::string& uri) {
                                      if (std::exchange(first, false)) {
                                          asked.set_value();
                                          answer.get_future().wait();
                                      }
                                      return uri == slow;
                                  })
            .value();
    });
    asked.get_future().wait();
    std::future<int> second = std::async(std::launch::async, [&] {
        return clean_recent_files(at("data"), [&](const std::string& uri) { return uri == other; })
            .value();
    });
    EXPECT_EQ(second.wait_for(std::chrono::seconds(10)), std::future_status::ready);
    answer.set_value();
    EXPECT_EQ(waits.get(), 1);
    EXPECT_EQ(second.get(), 1);
    EXPECT_EQ(uris_in(kList), std::vector<std::string>{"file:///home/u/c.txt"});
}

TEST_F(RecentClean, AListGLibCannotReadIsAnErrorAndLeftAsItWas) {
    const std::string text = "<xbel version=\"1.0\"><bookmark href=\"" + kDrive + "a\">";
    make_file(kList, text);
    const vermilion::Result<int> removed = clean();
    ASSERT_FALSE(removed);
    EXPECT_EQ(removed.error().message,
              "Could not read " + at(kList) + ": " + vermilion::kRecentFilesUnreadReason);
    EXPECT_EQ(bytes_of(kList), text);
}

} // namespace
