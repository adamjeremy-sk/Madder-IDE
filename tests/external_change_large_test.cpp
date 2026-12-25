// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the size question before a reload the user asks for (F12): File > Reload from Disk and
// the banner's Reload ask it for a file over the large-file limit. The banner of a save whose file
// read back wrong (LB-49). Real files, a recording host.

#include <gtest/gtest.h>

#include <glib.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/baseline.h"
#include "core/document_list.h"
#include "core/external_change.h"
#include "core/external_messages.h"
#include "core/file_hash.h"
#include "core/open_messages.h"
#include "core/text_format.h"
#include "ui/external_change_controller.h"
#include "ui/glib_timer.h"

namespace {

namespace fs = std::filesystem;

using vermilion::BannerKind;
using vermilion::Baseline;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::FileStamp;
using vermilion::ReloadAsk;
using vermilion::ScanResult;
using vermilion::TextFormat;
using vermilion::ui::BannerOffer;
using vermilion::ui::ExternalChangeController;
using vermilion::ui::ExternalChangeHost;
using vermilion::ui::GlibTimer;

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

void write_file(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// Lines of text, at least `bytes` bytes in all.
std::string text_of_size(std::uint64_t bytes) {
    std::string text;
    const std::string line = "a line of text\n";
    text.reserve(bytes + line.size());
    while (text.size() < bytes) {
        text += line;
    }
    return text;
}

constexpr std::uint64_t kMegabyte = 1048576;

struct Question {
    std::string message;
    std::string detail;
    std::string go_label;
    std::function<void(bool)> go;
};

struct OpenAsk {
    std::string message;
    std::string detail;
    std::function<void()> go;
};

// A host that records what the controller asks of it, and keeps the banner it shows.
class LargeHost : public ExternalChangeHost {
public:
    std::optional<PageState> page_state(DocumentId id) const override {
        auto found = pages.find(id);
        if (found == pages.end()) {
            return std::nullopt;
        }
        return found->second;
    }
    void set_baseline(DocumentId id, const FileStamp& stamp) override {
        baselines.emplace_back(id, stamp);
    }
    void show_banner(DocumentId, BannerOffer offer) override { banner = std::move(offer); }
    void hide_banner(DocumentId) override { ++hidden; }
    bool reload(DocumentId id, const ScanResult& scan, const std::string& text) override {
        reloads.push_back(id);
        (void)scan;
        (void)text;
        return true;
    }
    void mark_modified(DocumentId) override {}
    void deleted_on_disk(DocumentId) override {}
    void back_on_disk(DocumentId) override {}
    void show_diff(DocumentId id) override { diffs.push_back(id); }
    void save_again(DocumentId id) override { saves.push_back(id); }
    void ask_reload_anyway(const std::string& text, const std::string& detail,
                           std::function<void()> go) override {
        open_asks.push_back({text, detail, std::move(go)});
    }
    void ask_reload(const std::string& text, const std::string& detail, const std::string& label,
                    bool /*offer*/, std::function<void(bool)> go) override {
        questions.push_back({text, detail, label, std::move(go)});
    }
    bool confirm_large_reload() const override { return true; }
    void set_confirm_large_reload(bool) override {}
    void message(const std::string& text) override { messages.push_back(text); }

    std::map<DocumentId, PageState> pages;
    std::optional<BannerOffer> banner;
    int hidden = 0;
    std::vector<DocumentId> reloads;
    std::vector<DocumentId> diffs;
    std::vector<DocumentId> saves;
    std::vector<std::pair<DocumentId, FileStamp>> baselines;
    std::vector<Question> questions;
    std::vector<OpenAsk> open_asks;
    std::vector<std::string> messages;
};

class ExternalChangeLargeTest : public ::testing::Test {
protected:
    ExternalChangeLargeTest()
        : controller_(std::make_unique<ExternalChangeController>(
              list_, host_, std::make_unique<GlibTimer>(), 40)) {
        std::unique_ptr<gchar, decltype(&g_free)> made(
            g_dir_make_tmp("vermilion-large-XXXXXX", nullptr), &g_free);
        dir_ = made.get();
        controller_->set_large_file_limit(1);
    }

    ~ExternalChangeLargeTest() override {
        controller_.reset();
        std::error_code error;
        fs::remove_all(dir_, error);
    }

    // A file with `text`, a document for it and a quiet page whose baseline is the file as it is.
    DocumentId open(const std::string& name, const std::string& text) {
        const std::string path = (fs::path(dir_) / name).string();
        write_file(path, text);
        DocumentId id = list_.add_file(path, name, TextFormat{}, false);
        ExternalChangeHost::PageState state;
        state.quiet = true;
        FileStamp stamp;
        vermilion::Result<vermilion::FileHash> hashed = vermilion::hash_file_blocking(path);
        stamp.size = hashed.is_ok() ? hashed.value().size : 0;
        stamp.hash =
            hashed.is_ok() ? std::optional<std::uint64_t>(hashed.value().hash) : std::nullopt;
        state.baseline = Baseline{path, stamp};
        host_.pages[id] = state;
        return id;
    }

    // The same after a save whose file, read back, was not what was saved. Looks at the file; the
    // banner is then in host_.banner.
    DocumentId open_wrong_save(const std::string& text) {
        const DocumentId id = open("a.txt", text);
        list_.set_modified(id, true);
        host_.pages[id].not_as_saved = true;
        controller_->check(id);
        wait_quiet();
        return id;
    }

    void wait_quiet() {
        ASSERT_TRUE(pump_until([this] { return !controller_->busy(); }));
    }

    std::string path_of(DocumentId id) const { return list_.find(id)->path; }

    std::string dir_;
    DocumentList list_;
    LargeHost host_;
    std::unique_ptr<ExternalChangeController> controller_;
};

// A file over the limit asks the open-time size question before the reload reads it.
TEST_F(ExternalChangeLargeTest, ReloadFromDiskAsksTheSizeQuestionFirst) {
    const std::string text = text_of_size(kMegabyte + 1000);
    DocumentId id = open("big.txt", text);
    controller_->reload_from_disk(id);
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    const vermilion::OpenQuestion expected = vermilion::large_file_question("big.txt", text.size());
    EXPECT_EQ(host_.open_asks[0].message, expected.message);
    EXPECT_EQ(host_.open_asks[0].detail, expected.detail);
    EXPECT_TRUE(host_.reloads.empty());
    EXPECT_TRUE(host_.questions.empty());
    host_.open_asks[0].go();
    wait_quiet();
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
    EXPECT_TRUE(host_.questions.empty());
}

// The size question replaces the reload's own question about a large file (over 10 MB).
TEST_F(ExternalChangeLargeTest, TheSizeQuestionReplacesTheLargeReloadQuestion) {
    DocumentId id = open("huge.txt", text_of_size(vermilion::kLargeFileBytes + 1000));
    controller_->reload_from_disk(id);
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    host_.open_asks[0].go();
    wait_quiet();
    EXPECT_TRUE(host_.questions.empty());
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
}

// An edited document still asks about its changes, after the size question.
TEST_F(ExternalChangeLargeTest, AnEditedDocumentAsksAboutItsChangesAfterTheSize) {
    const std::string text = text_of_size(kMegabyte + 1000);
    DocumentId id = open("edited.txt", text);
    list_.set_modified(id, true);
    controller_->reload_from_disk(id);
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    EXPECT_TRUE(host_.questions.empty());
    host_.open_asks[0].go();
    wait_quiet();
    ASSERT_EQ(host_.questions.size(), 1u);
    const vermilion::ReloadQuestion expected =
        vermilion::reload_question("edited.txt", ReloadAsk::DiscardChanges, text.size());
    EXPECT_EQ(host_.questions[0].message, expected.message);
    EXPECT_TRUE(host_.reloads.empty());
    host_.questions[0].go(false);
    wait_quiet();
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
}

TEST_F(ExternalChangeLargeTest, AFileUnderTheLimitReloadsWithoutTheQuestion) {
    DocumentId id = open("small.txt", text_of_size(kMegabyte - 1000));
    controller_->reload_from_disk(id);
    wait_quiet();
    EXPECT_TRUE(host_.open_asks.empty());
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
}

// Cancel (the question's go never runs) changes nothing, and the controller is free again.
TEST_F(ExternalChangeLargeTest, NoAnswerNoReload) {
    DocumentId id = open("left.txt", text_of_size(kMegabyte + 1000));
    controller_->reload_from_disk(id);
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    pump_for(100);
    EXPECT_TRUE(host_.reloads.empty());
    EXPECT_FALSE(controller_->busy());
}

// An answer that comes while the page is busy (it loads, saves or is locked) only says so.
TEST_F(ExternalChangeLargeTest, AnAnswerWhileThePageIsBusySaysSo) {
    DocumentId id = open("busy.txt", text_of_size(kMegabyte + 1000));
    controller_->reload_from_disk(id);
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    host_.pages[id].quiet = false;
    host_.open_asks[0].go();
    wait_quiet();
    EXPECT_TRUE(host_.reloads.empty());
    EXPECT_EQ(host_.messages,
              (std::vector<std::string>{vermilion::reload_busy_message("busy.txt")}));
}

// An answer that comes after the controller is gone does nothing.
TEST_F(ExternalChangeLargeTest, ALateAnswerDoesNothing) {
    DocumentId id = open("late.txt", text_of_size(kMegabyte + 1000));
    controller_->reload_from_disk(id);
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    controller_.reset();
    host_.open_asks[0].go();
    pump_for(100);
    EXPECT_TRUE(host_.reloads.empty());
}

// The banner's Reload asks the size question too, for a file over the limit.
TEST_F(ExternalChangeLargeTest, TheBannersReloadAsksTheSizeQuestion) {
    DocumentId id = open("banner.txt", "small at first\n");
    list_.set_modified(id, true);
    const std::string text = text_of_size(kMegabyte + 1000);
    write_file(path_of(id), text);
    controller_->check(id);
    ASSERT_TRUE(pump_until([this] { return host_.banner.has_value() && !controller_->busy(); }));
    host_.banner->on_primary();
    wait_quiet();
    ASSERT_EQ(host_.open_asks.size(), 1u);
    EXPECT_EQ(host_.open_asks[0].message,
              vermilion::large_file_question("banner.txt", text.size()).message);
    EXPECT_TRUE(host_.reloads.empty());
    host_.open_asks[0].go();
    wait_quiet();
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
}

TEST_F(ExternalChangeLargeTest, TheBannersReloadUnderTheLimitReloadsAtOnce) {
    DocumentId id = open("plain.txt", "small at first\n");
    list_.set_modified(id, true);
    write_file(path_of(id), "still small\n");
    controller_->check(id);
    ASSERT_TRUE(pump_until([this] { return host_.banner.has_value() && !controller_->busy(); }));
    host_.banner->on_primary();
    wait_quiet();
    EXPECT_TRUE(host_.open_asks.empty());
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
}

// LB-49: nothing is reloaded by itself over the text that may be the only good one.
TEST_F(ExternalChangeLargeTest, AWrongSaveOffersToSaveAgain) {
    const DocumentId id = open_wrong_save("one\n");
    EXPECT_TRUE(host_.reloads.empty());
    ASSERT_TRUE(host_.banner.has_value());
    EXPECT_EQ(host_.banner->text, vermilion::banner_text(BannerKind::NotAsSaved, "a.txt"));
    EXPECT_EQ(host_.banner->primary, "Save Again");
    EXPECT_EQ(host_.banner->secondary, "Reload");
    EXPECT_EQ(host_.banner->third, "Show diff");
    host_.banner->on_third();
    EXPECT_EQ(host_.diffs, (std::vector<DocumentId>{id}));
    EXPECT_EQ(host_.hidden, 0);
    host_.banner->on_primary();
    EXPECT_EQ(host_.saves, (std::vector<DocumentId>{id}));
    EXPECT_EQ(host_.hidden, 0); // until the save has gone well
    EXPECT_TRUE(host_.reloads.empty());
}

TEST_F(ExternalChangeLargeTest, AWrongSaveAsksBeforeItReloads) {
    const DocumentId id = open_wrong_save("one\n");
    ASSERT_TRUE(host_.banner.has_value());
    host_.banner->on_secondary();
    wait_quiet();
    EXPECT_TRUE(host_.reloads.empty());
    ASSERT_EQ(host_.questions.size(), 1u);
    host_.questions[0].go(false);
    wait_quiet();
    EXPECT_EQ(host_.reloads, (std::vector<DocumentId>{id}));
    EXPECT_TRUE(host_.saves.empty());
}

// The file still holds what it held after the save, with a new time: the next save has nothing to
// ask, so the time is taken over.
TEST_F(ExternalChangeLargeTest, AWrongSaveThatIsTouchedTakesTheNewTime) {
    const DocumentId id = open_wrong_save("one\n");
    ASSERT_EQ(host_.baselines.size(), 1u);
    EXPECT_EQ(host_.baselines[0].first, id);
    EXPECT_NE(host_.baselines[0].second.mtime_us, 0);
    EXPECT_EQ(host_.baselines[0].second.hash, host_.pages[id].baseline->stamp.hash);
}

TEST_F(ExternalChangeLargeTest, AWrongSaveOverTenMegabytesHasNoShowDiff) {
    open_wrong_save(text_of_size(vermilion::kLargeFileBytes + 1));
    ASSERT_TRUE(host_.banner.has_value());
    EXPECT_EQ(host_.banner->primary, "Save Again");
    EXPECT_TRUE(host_.banner->third.empty());
}

} // namespace
