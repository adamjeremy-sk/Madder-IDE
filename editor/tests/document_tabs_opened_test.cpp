// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of DocumentTabs::add_file's id and of Callbacks::opened, on a real display (they skip
// without one): only the first load of a file that add_file opened tells the window. And of the
// baseline a load brings (F1): the tab shows the bytes the probe checked and takes their stamp.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/document_list.h"
#include "core/open_timing.h"
#include "core/text_format.h"
#include "core/text_scan.h"
#include "test_resource.h"
#include "ui/document_observer.h"
#include "ui/document_tabs.h"
#include "ui/file_probe.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::LoadTimes;
using vermilion::ScanResult;
using vermilion::TextEncoding;
using vermilion::ui::DocumentTabs;

bool g_display = false;

// The test's own folder: the cache (the scheme file is written there) and the files it opens.
std::string& test_root() {
    static std::string root;
    return root;
}

bool pump_until(const std::function<bool()>& done) {
    gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

void pump_for(int ms) {
    gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// Writes `bytes` to a new file in the test's folder and returns its path.
std::string write_file(const std::string& name, const std::string& bytes) {
    const std::string path = (fs::path(test_root()) / name).string();
    std::ofstream out(path, std::ios::binary);
    out << bytes;
    return path;
}

// What a FileProbe finds in the file at path, as the window gets it before the file opens: the
// scan with its bytes and the file's time.
ScanResult probe(const std::string& path) {
    std::optional<ScanResult> found;
    vermilion::ui::FileProbe reading(
        path,
        vermilion::ui::FileProbe::Callbacks{
            [](int) {},
            [&found](const vermilion::ui::FileProbe::Result& result) { found = result.scan; }});
    EXPECT_TRUE(pump_until([&found] { return found.has_value(); }));
    return found.value_or(ScanResult{});
}

// Gives the file at path this modified time, in whole seconds since the Unix epoch.
void set_time(const std::string& path, time_t seconds) {
    const struct timespec times[2] = {{seconds, 0}, {seconds, 0}};
    EXPECT_EQ(utimensat(AT_FDCWD, path.c_str(), times, 0), 0);
}

// Notes the file times the tabs report.
class TimeObserver : public vermilion::ui::DocumentObserver {
public:
    void document_edited(DocumentId /*id*/, std::uint64_t /*chars*/) override {}
    void document_modified(DocumentId /*id*/, bool /*modified*/) override {}
    void document_saved(DocumentId /*id*/) override {}
    void document_reloading(DocumentId /*id*/) override {}
    void document_synced(DocumentId id, std::optional<std::int64_t> file_mtime_us) override {
        synced.emplace_back(id, file_mtime_us);
    }
    void document_deleted_on_disk(DocumentId /*id*/, std::uint64_t /*chars*/) override {}
    void document_closing(DocumentId /*id*/) override {}

    std::vector<std::pair<DocumentId, std::optional<std::int64_t>>> synced;
};

class TabsOpenedTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-opened-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            test_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", test_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    static void TearDownTestSuite() {
        std::error_code error;
        fs::remove_all(test_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        tabs = std::make_unique<DocumentTabs>(list, callbacks(true));
    }

    // The tabs' callbacks; `with_opened` false leaves Callbacks::opened empty.
    DocumentTabs::Callbacks callbacks(bool with_opened) {
        DocumentTabs::Callbacks result{
            [] {},
            [](DocumentId) {},
            [this](const std::string& line) { events.push_back("message:" + line); },
            [this](const std::string&, const std::string&) { ++failed; },
            [](DocumentId, vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
            [this](DocumentId) { ++settled; },
            {}};
        if (with_opened) {
            result.opened = [this](DocumentId id) {
                opened.push_back(id);
                events.push_back("opened");
            };
        }
        return result;
    }

    // Whether no page is loading.
    bool idle() const {
        for (const vermilion::DocumentRecord& record : list.records()) {
            const vermilion::ui::EditorPage* page = tabs->editor(record.id); // borrowed
            if (page != nullptr && page->loading()) {
                return false;
            }
        }
        return true;
    }

    DocumentList list;
    TimeObserver observer;
    std::unique_ptr<DocumentTabs> tabs; // after list and observer, which it uses
    std::vector<DocumentId> opened;
    std::vector<std::string> events;
    int failed = 0;
    int settled = 0;
};

TEST_F(TabsOpenedTest, AddFileReturnsTheNewDocument) {
    const std::string path = write_file("new.txt", "one\n");
    const std::optional<DocumentId> id = tabs->add_file(path, "new.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    const vermilion::DocumentRecord* record = list.find(*id);
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->path, path);
    EXPECT_EQ(list.active(), id);
    EXPECT_TRUE(pump_until([this] { return idle(); }));
}

TEST_F(TabsOpenedTest, AnOpenFileReturnsNothingAndItsTabIsSelected) {
    const std::string path = write_file("twice.txt", "two\n");
    const std::optional<DocumentId> first = tabs->add_file(path, "twice.txt", probe(path));
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(pump_until([this] { return idle(); }));
    tabs->add_untitled();
    EXPECT_NE(list.active(), first);
    EXPECT_EQ(tabs->add_file(path, "twice.txt", probe(path)), std::nullopt);
    EXPECT_EQ(list.active(), first);
    EXPECT_EQ(list.records().size(), 2u);
    pump_for(100);
    EXPECT_EQ(opened, (std::vector<DocumentId>{*first}));
}

TEST_F(TabsOpenedTest, OpenedOnceWhenTheFirstLoadHasEnded) {
    const std::string path = write_file("first.txt", "first\n");
    const std::optional<DocumentId> id = tabs->add_file(path, "first.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    EXPECT_TRUE(opened.empty());
    ASSERT_TRUE(pump_until([this] { return !opened.empty(); }));
    pump_for(100);
    EXPECT_EQ(opened, (std::vector<DocumentId>{*id}));
    // The "Opened" line comes first.
    ASSERT_GE(events.size(), 2u);
    EXPECT_EQ(events.back(), "opened");
    EXPECT_EQ(events[events.size() - 2].rfind("message:Opened ", 0), 0u);
}

TEST_F(TabsOpenedTest, AReadOnlyLoadCountsAsOpened) {
    // Bytes that are not UTF-8 loaded as UTF-8: the page shows escapes and becomes read-only.
    const std::string bytes = "a\xff"
                              "b\n";
    const std::string path = write_file("odd.txt", bytes);
    ScanResult scan = probe(path);
    scan.format.encoding = TextEncoding::Utf8;
    const std::optional<DocumentId> id = tabs->add_file(path, "odd.txt", scan);
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty(); }));
    EXPECT_EQ(opened, (std::vector<DocumentId>{*id}));
    const vermilion::DocumentRecord* record = list.find(*id);
    ASSERT_NE(record, nullptr);
    EXPECT_TRUE(record->read_only);
}

// LB-17: UTF-16 with half a surrogate pair failed to load, which closed the tab. It opens read-only
// now, as bad UTF-8 does, and stays a UTF-16 document.
TEST_F(TabsOpenedTest, HalfASurrogatePairOpensReadOnly) {
    const std::string path = write_file("broken.txt", std::string("\xFF\xFE\x00\xD8"
                                                                  "a\x00",
                                                                  6));
    const std::optional<DocumentId> id = tabs->add_file(path, "broken.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty(); }));
    EXPECT_EQ(opened, (std::vector<DocumentId>{*id}));
    EXPECT_EQ(failed, 0);
    const vermilion::DocumentRecord* record = list.find(*id);
    ASSERT_NE(record, nullptr);
    EXPECT_TRUE(record->read_only);
    EXPECT_EQ(record->format.encoding, TextEncoding::Utf16Le);
    EXPECT_TRUE(record->format.bom);
}

TEST_F(TabsOpenedTest, NotOpenedAgainAfterReopenAs) {
    const std::string path = write_file("again.txt", "again\n");
    const std::optional<DocumentId> id = tabs->add_file(path, "again.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty() && idle(); }));
    const std::size_t lines = events.size();
    tabs->reopen(*id, TextEncoding::Latin1);
    ASSERT_TRUE(pump_until([this, lines] { return events.size() > lines && idle(); }));
    pump_for(100);
    EXPECT_EQ(opened, (std::vector<DocumentId>{*id}));
    EXPECT_EQ(events.back().rfind("message:Opened ", 0), 0u);
}

TEST_F(TabsOpenedTest, NotOpenedAgainAfterAReload) {
    const std::string path = write_file("reload.txt", "old\n");
    const std::optional<DocumentId> id = tabs->add_file(path, "reload.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty() && idle(); }));
    write_file("reload.txt", "new text\n");
    ASSERT_TRUE(tabs->reload(*id, probe(path), "Reloaded for the test"));
    ASSERT_TRUE(pump_until([this] { return events.back() == "message:Reloaded for the test"; }));
    pump_for(100);
    EXPECT_EQ(opened, (std::vector<DocumentId>{*id}));
}

TEST_F(TabsOpenedTest, NotOpenedForAnUntitledOrARecoveredDocument) {
    tabs->add_untitled();
    DocumentTabs::Recovered recovered;
    recovered.path = write_file("kept.txt", "on disk\n");
    recovered.text = "from the copy\n";
    tabs->add_recovered(recovered);
    pump_for(200);
    EXPECT_TRUE(opened.empty());
    EXPECT_EQ(list.records().size(), 2u);
}

TEST_F(TabsOpenedTest, EachFileIsOpenedOnce) {
    const std::string one = write_file("one.txt", "1\n");
    const std::string two = write_file("two.txt", "2\n");
    const std::optional<DocumentId> first = tabs->add_file(one, "one.txt", probe(one));
    const std::optional<DocumentId> second = tabs->add_file(two, "two.txt", probe(two));
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    ASSERT_TRUE(pump_until([this] { return opened.size() == 2u && idle(); }));
    pump_for(100);
    ASSERT_EQ(opened.size(), 2u);
    EXPECT_NE(opened[0], opened[1]);
    for (DocumentId id : opened) {
        EXPECT_TRUE(id == *first || id == *second);
    }
}

TEST_F(TabsOpenedTest, AFirstLoadKeepsItsTimes) {
    const std::string path = write_file("timed.txt", "one\ntwo\n");
    const gint64 before = g_get_monotonic_time();
    const std::optional<DocumentId> id = tabs->add_file(path, "timed.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty() && idle(); }));
    const gint64 after = g_get_monotonic_time();
    const LoadTimes times = tabs->editor(*id)->load_times();
    EXPECT_GE(times.started_us, before);
    EXPECT_GT(times.read_us, 0);
    EXPECT_GT(times.language_us, 0);
    // The read ends before the language is set, and both end before `after`.
    EXPECT_LE(times.started_us + times.read_us + times.language_us, after);
}

TEST_F(TabsOpenedTest, ReopenAsStartsTheTimesAgain) {
    const std::string path = write_file("retimed.txt", "again\n");
    const std::optional<DocumentId> id = tabs->add_file(path, "retimed.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty() && idle(); }));
    const LoadTimes first = tabs->editor(*id)->load_times();
    const std::size_t lines = events.size();
    // Reopen as reads the file first; its load starts the times again.
    tabs->reopen(*id, TextEncoding::Latin1);
    ASSERT_TRUE(pump_until([this, lines] { return events.size() > lines && idle(); }));
    const LoadTimes again = tabs->editor(*id)->load_times();
    EXPECT_GT(again.started_us, first.started_us + first.read_us + first.language_us);
    EXPECT_GT(again.read_us, 0);
    EXPECT_GT(again.language_us, 0);
}

TEST_F(TabsOpenedTest, AnUntitledPageHasNoTimes) {
    tabs->add_untitled();
    ASSERT_EQ(list.records().size(), 1u);
    const LoadTimes times = tabs->editor(list.records().front().id)->load_times();
    EXPECT_EQ(times.started_us, 0);
    EXPECT_EQ(times.read_us, 0);
    EXPECT_EQ(times.language_us, 0);
}

TEST_F(TabsOpenedTest, AnEmptyOpenedCallbackIsAllowed) {
    tabs.reset();
    tabs = std::make_unique<DocumentTabs>(list, callbacks(false));
    const std::string path = write_file("quiet.txt", "quiet\n");
    ASSERT_TRUE(tabs->add_file(path, "quiet.txt", probe(path)).has_value());
    ASSERT_TRUE(pump_until([this] { return idle() && !events.empty(); }));
    EXPECT_EQ(events.back().rfind("message:Opened ", 0), 0u);
    EXPECT_TRUE(opened.empty());
}

// F1: the tab shows the bytes the probe checked, even when the file changed after the check, and
// their stamp is its baseline; the file is not opened again (inotify sees every open of it).
// 1797033600 is 2026-12-12 00:00:00 UTC.
TEST_F(TabsOpenedTest, AnOpenShowsTheCheckedBytesAndTakesTheirStamp) {
    const std::string path = write_file("checked.txt", "checked\n");
    set_time(path, 1797033600);
    const ScanResult scan = probe(path);
    write_file("checked.txt", "changed after the check\n");
    set_time(path, 1797037200);
    const int watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    ASSERT_GE(watch, 0);
    ASSERT_GE(inotify_add_watch(watch, path.c_str(), IN_OPEN), 0);
    const std::optional<DocumentId> id = tabs->add_file(path, "checked.txt", scan);
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty() && idle(); }));
    pump_for(100);
    const vermilion::ui::EditorPage* page = tabs->editor(*id); // borrowed
    ASSERT_NE(page, nullptr);
    EXPECT_EQ(page->text(), "checked\n");
    ASSERT_TRUE(page->baseline().has_value());
    EXPECT_EQ(page->baseline()->path, path);
    EXPECT_EQ(page->baseline()->stamp.mtime_us, std::int64_t{1797033600000000});
    EXPECT_EQ(page->baseline()->stamp.size, 8u);
    EXPECT_EQ(page->baseline()->stamp.hash, scan.hash);
    alignas(struct inotify_event) char events_read[4096];
    errno = 0;
    EXPECT_EQ(read(watch, events_read, sizeof events_read), -1);
    EXPECT_EQ(errno, EAGAIN);
    close(watch);
}

// F1: a reload shows the bytes its probe checked and takes their stamp, as an open does.
TEST_F(TabsOpenedTest, AReloadShowsTheCheckedBytesAndTakesTheirStamp) {
    const std::string path = write_file("reloaded.txt", "first\n");
    const std::optional<DocumentId> id = tabs->add_file(path, "reloaded.txt", probe(path));
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !opened.empty() && idle(); }));
    write_file("reloaded.txt", "second\n");
    set_time(path, 1797033600);
    const ScanResult scan = probe(path);
    write_file("reloaded.txt", "third, after the check\n");
    set_time(path, 1797037200);
    ASSERT_TRUE(tabs->reload(*id, scan, "Reloaded for the test"));
    ASSERT_TRUE(pump_until([this] { return events.back() == "message:Reloaded for the test"; }));
    const vermilion::ui::EditorPage* page = tabs->editor(*id); // borrowed
    ASSERT_NE(page, nullptr);
    EXPECT_EQ(page->text(), "second\n");
    ASSERT_TRUE(page->baseline().has_value());
    EXPECT_EQ(page->baseline()->stamp.mtime_us, std::int64_t{1797033600000000});
    EXPECT_EQ(page->baseline()->stamp.size, 7u);
    EXPECT_EQ(page->baseline()->stamp.hash, scan.hash);
}

// The observer gets the time of the checked bytes, not the file's time after the load, and the
// tabs settle once.
TEST_F(TabsOpenedTest, TheObserverGetsTheTimeOfTheCheckedBytes) {
    tabs->set_observer(&observer);
    const std::string path = write_file("observed.txt", "observed\n");
    set_time(path, 1797033600);
    const ScanResult scan = probe(path);
    set_time(path, 1797037200);
    const std::optional<DocumentId> id = tabs->add_file(path, "observed.txt", scan);
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(pump_until([this] { return !observer.synced.empty() && idle(); }));
    pump_for(100);
    ASSERT_EQ(observer.synced.size(), 1u);
    EXPECT_EQ(observer.synced[0].first, *id);
    EXPECT_EQ(observer.synced[0].second, std::optional<std::int64_t>(1797033600000000));
    EXPECT_EQ(settled, 1);
    tabs->set_observer(nullptr);
}

// A file that comes late (LB-31) opens at its place among the tabs, and neither the tab in front
// nor the keyboard moves.
TEST_F(TabsOpenedTest, AFileThatOpensBehindLeavesTheTabInFront) {
    GtkWidget* window = gtk_window_new(); // destroyed below
    gtk_window_set_child(GTK_WINDOW(window), tabs->widget());
    const std::string first = write_file("behind1.txt", "one\n");
    const std::string second = write_file("behind2.txt", "two\n");
    const std::string late = write_file("late.txt", "late\n");
    tabs->add_file(first, "behind1.txt", probe(first));
    tabs->add_file(second, "behind2.txt", probe(second));
    const std::optional<DocumentId> active = list.active();
    ASSERT_TRUE(active.has_value());
    GtkWidget* focus = gtk_root_get_focus(GTK_ROOT(window));
    const std::optional<DocumentId> opened = tabs->add_file(late, "late.txt", probe(late), 1);
    ASSERT_TRUE(opened.has_value());
    EXPECT_EQ(list.active(), active);
    EXPECT_EQ(list.index_of(*opened), std::optional<std::size_t>(1));
    GtkNotebook* notebook = GTK_NOTEBOOK(gtk_widget_get_first_child(tabs->widget()));
    EXPECT_EQ(gtk_notebook_get_current_page(notebook), 2);
    EXPECT_EQ(gtk_notebook_page_num(notebook, tabs->editor(*opened)->widget()), 1);
    EXPECT_EQ(gtk_root_get_focus(GTK_ROOT(window)), focus);
    ASSERT_TRUE(pump_until([&] { return !tabs->editor(*opened)->loading(); }));
    EXPECT_EQ(tabs->editor(*opened)->text(), "late\n");
    EXPECT_EQ(list.active(), active);
    tabs.reset();
    gtk_window_destroy(GTK_WINDOW(window));
}

TEST_F(TabsOpenedTest, AFileThatWouldOpenBehindNothingIsInFront) {
    const std::string only = write_file("only.txt", "only\n");
    const std::optional<DocumentId> opened = tabs->add_file(only, "only.txt", probe(only), 5);
    ASSERT_TRUE(opened.has_value());
    EXPECT_EQ(list.active(), opened);
}

} // namespace
