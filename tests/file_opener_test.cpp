// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of FileOpener on a real main loop and real files (no window and no display): how long the
// check of the file being opened took, the paths refused before any check (LB-3), and the look at a
// path off the main thread (LB-25).

#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "core/encrypted_place.h"
#include "core/open_arguments.h"
#include "core/open_messages.h"
#include "core/open_queue.h"
#include "core/text_scan.h"
#include "quoted.h"
#include "ui/file_opener.h"

namespace {

namespace fs = std::filesystem;
using vermilion::ScanResult;
using vermilion::ui::FileOpener;

// Runs the main loop until `done` is true, for at most ten seconds.
bool pump_until(const std::function<bool()>& done) {
    const gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

class FileOpenerCheckTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::unique_ptr<gchar, decltype(&g_free)> folder(
            g_dir_make_tmp("vermilion-opener-XXXXXX", nullptr), &g_free);
        ASSERT_NE(folder, nullptr);
        root_ = folder.get();
    }

    void TearDown() override {
        opener_.reset();
        std::error_code error;
        fs::remove_all(root_, error);
    }

    // Writes a plain text file of at least `bytes` bytes and returns its path.
    std::string write_file(const std::string& name, std::size_t bytes) {
        const std::string path = (fs::path(root_) / name).string();
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream out(path, std::ios::binary);
        const std::string line = "a line of plain text\n";
        for (std::size_t written = 0; written < bytes; written += line.size()) {
            out << line;
        }
        return path;
    }

    // Makes opener_. Its open callback notes the file's title and the opener's check_us() at that
    // moment, then holds the main loop for `pause_ms` (the next file's check starts after it).
    void make_opener(int pause_ms) {
        opener_ = std::make_unique<FileOpener>(
            nullptr,
            FileOpener::Callbacks{[this](const std::string& message) {
                                      if (message.rfind("Checking", 0) != 0) {
                                          messages_.push_back(message);
                                      }
                                  },
                                  [this](const std::string&, const std::string&) { ++errors_; },
                                  [](const std::string&) { return false; },
                                  [this, pause_ms](const std::string&, const std::string& title,
                                                   const ScanResult&, bool) {
                                      titles_.push_back(title);
                                      late_.push_back(opener_->late() != nullptr);
                                      checks_.push_back(opener_->check_us());
                                      g_usleep(static_cast<gulong>(pause_ms) * 1000);
                                  },
                                  [this] { ++idle_; }});
    }

    std::string root_;
    std::unique_ptr<FileOpener> opener_;
    std::vector<std::string> titles_;
    std::vector<std::int64_t> checks_;
    std::vector<bool> late_;            // of each title: whether the opener called it late
    std::vector<std::string> messages_; // the status lines but the checks' progress
    int errors_ = 0;
    int idle_ = 0;
};

TEST_F(FileOpenerCheckTest, BeforeTheFirstCheckTheTimeIsZero) {
    make_opener(0);
    EXPECT_EQ(opener_->check_us(), 0);
}

TEST_F(FileOpenerCheckTest, TheCheckOfAFileIsTimed) {
    make_opener(0);
    const std::string path = write_file("one.txt", 256 * 1024);
    const gint64 before = g_get_monotonic_time();
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    const gint64 after = g_get_monotonic_time();
    ASSERT_EQ(titles_, std::vector<std::string>{"one.txt"});
    EXPECT_EQ(errors_, 0);
    EXPECT_GT(checks_.at(0), 0);
    EXPECT_LE(checks_.at(0), after - before);
    EXPECT_EQ(opener_->check_us(), checks_.at(0)); // kept until the next check
}

TEST_F(FileOpenerCheckTest, EachFileHasATimeOfItsOwn) {
    // The open callback of the first file holds the main loop for 300 ms, and the second file's
    // check starts only after it: a time counted from the first check would be 300 ms or more.
    make_opener(300);
    const std::string first = write_file("first.txt", 64 * 1024);
    const std::string second = write_file("second.txt", 100);
    opener_->open_paths({first, second});
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    ASSERT_EQ(titles_, (std::vector<std::string>{"first.txt", "second.txt"}));
    EXPECT_GT(checks_.at(1), 0);
    EXPECT_LT(checks_.at(1), 300 * 1000);
}

TEST_F(FileOpenerCheckTest, AFileThatIsAlreadyOpenIsNotChecked) {
    make_opener(0);
    const std::string path = write_file("one.txt", 1000);
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    const std::int64_t first = opener_->check_us();
    // An opener whose files are all open already: nothing is checked, and the time stays.
    FileOpener open_already(
        nullptr, FileOpener::Callbacks{
                     [](const std::string&) {}, [](const std::string&, const std::string&) {},
                     [](const std::string&) { return true; },
                     [](const std::string&, const std::string&, const ScanResult&, bool) {},
                     [this] { ++idle_; }});
    open_already.open_path(path);
    ASSERT_TRUE(pump_until([this] { return idle_ == 2; }));
    EXPECT_EQ(open_already.check_us(), 0);
    EXPECT_EQ(opener_->check_us(), first);
}

// LB-25: a look that does not come back, as on a network share that has stopped answering. `looks`
// counts the looks begun; each waits until `answer` is true.
struct Share {
    std::atomic<int> looks{0};
    std::atomic<bool> answer{false};
    std::atomic<bool> off_main{true}; // no look ran on the thread that made the share
    const std::thread::id main = std::this_thread::get_id();

    vermilion::PathLook look(const std::string& path) {
        if (std::this_thread::get_id() == main) {
            off_main = false;
            return vermilion::look_at_path(path); // waiting here would never end
        }
        ++looks;
        while (!answer) {
            g_usleep(1000);
        }
        return vermilion::look_at_path(path);
    }
};

// A looker for which every path with "dead" in its name lies on `share`.
FileOpener::Looker dead_looker(const std::shared_ptr<Share>& share) {
    return [share](const std::string& path) {
        return path.find("dead") == std::string::npos ? vermilion::look_at_path(path)
                                                      : share->look(path);
    };
}

TEST_F(FileOpenerCheckTest, AShareThatDoesNotAnswerHoldsUpNeitherTheOthersNorTheMainLoop) {
    make_opener(0);
    const auto share = std::make_shared<Share>();
    opener_->set_looker(dead_looker(share));
    opener_->set_waits(30, 60000);
    const std::string dead = write_file("dead.txt", 100);
    const std::string first = write_file("first.txt", 100);
    const std::string second = write_file("second.txt", 100);
    opener_->open_paths({first, dead, second});
    ASSERT_TRUE(pump_until([this] { return titles_.size() == 2; }));
    EXPECT_EQ(titles_, (std::vector<std::string>{"first.txt", "second.txt"}));
    EXPECT_EQ(late_, (std::vector<bool>{false, false}));
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_TRUE(opener_->waiting());
    // Another file asked for meanwhile opens at once.
    opener_->open_path(write_file("third.txt", 100));
    ASSERT_TRUE(pump_until([this] { return idle_ == 2; }));
    share->answer = true;
    ASSERT_TRUE(pump_until([this] { return idle_ == 3; }));
    EXPECT_EQ(titles_,
              (std::vector<std::string>{"first.txt", "second.txt", "third.txt", "dead.txt"}));
    EXPECT_EQ(late_, (std::vector<bool>{false, false, false, true}));
    EXPECT_FALSE(opener_->waiting());
    EXPECT_EQ(opener_->late(), nullptr);
    EXPECT_EQ(errors_, 0);
    EXPECT_TRUE(share->off_main);
}

TEST_F(FileOpenerCheckTest, AnAnswerWithinTheWaitKeepsTheOrder) {
    make_opener(0);
    const auto share = std::make_shared<Share>();
    opener_->set_looker(dead_looker(share));
    opener_->set_waits(5000, 60000);
    opener_->open_paths({write_file("dead.txt", 100), write_file("after.txt", 100)});
    ASSERT_TRUE(pump_until([&share] { return share->looks == 1; }));
    const gint64 end = g_get_monotonic_time() + 50 * 1000;
    pump_until([end] { return g_get_monotonic_time() >= end; });
    EXPECT_TRUE(titles_.empty());
    share->answer = true;
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(titles_, (std::vector<std::string>{"dead.txt", "after.txt"}));
    EXPECT_EQ(late_, (std::vector<bool>{false, false}));
}

// After the longer wait the status bar names the file, once, and the window is idle meanwhile.
TEST_F(FileOpenerCheckTest, ASilentFileIsNamedOnTheStatusBarAndIsLate) {
    make_opener(0);
    const auto share = std::make_shared<Share>();
    opener_->set_looker(dead_looker(share));
    opener_->set_waits(10, 40);
    const std::string dead = write_file("dead.txt", 100);
    vermilion::OpenBatch batch;
    batch.paths = {dead};
    batch.kept = true;
    opener_->open_batch(batch);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(messages_, std::vector<std::string>{vermilion::waiting_message({dead})});
    ASSERT_EQ(opener_->kept_waiting().size(), 1u);
    EXPECT_EQ(opener_->kept_waiting()[0].path, dead);
    share->answer = true;
    ASSERT_TRUE(pump_until([this] { return idle_ == 2; }));
    EXPECT_EQ(late_, std::vector<bool>{true});
    EXPECT_TRUE(opener_->kept_waiting().empty());
}

// A tab whose share has gone silent is selected without asking the disk.
TEST_F(FileOpenerCheckTest, AFileWithATabIsNotLookedAt) {
    const auto share = std::make_shared<Share>();
    int selected = 0;
    FileOpener::Callbacks callbacks{
        [](const std::string&) {}, [this](const std::string&, const std::string&) { ++errors_; },
        [&selected](const std::string&) {
            ++selected;
            return true;
        },
        [](const std::string&, const std::string&, const ScanResult&, bool) {},
        [this] { ++idle_; }};
    callbacks.is_open = [](const std::string&) { return true; };
    opener_ = std::make_unique<FileOpener>(nullptr, callbacks);
    opener_->set_looker(dead_looker(share));
    opener_->open_path("/dead/one.txt");
    EXPECT_EQ(idle_, 1);
    EXPECT_EQ(selected, 1);
    EXPECT_EQ(share->looks, 0);
}

// Open Recent and the reopened tabs say themselves what became of a file that is gone.
TEST_F(FileOpenerCheckTest, ABatchCanTakeItsRefusalsItself) {
    make_opener(0);
    const std::string missing = (fs::path(root_) / "missing.txt").string();
    std::vector<std::string> refused;
    vermilion::OpenBatch batch;
    batch.paths = {missing, root_, write_file("a.txt", 100)};
    batch.refused = [&refused](const std::string& path, vermilion::PathKind kind) {
        refused.push_back(path + (kind == vermilion::PathKind::Missing ? " missing" : " other"));
    };
    opener_->open_batch(batch);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(refused, (std::vector<std::string>{missing + " missing", root_ + " other"}));
    EXPECT_EQ(titles_, std::vector<std::string>{"a.txt"});
    EXPECT_EQ(errors_, 0);
}

// A share that goes silent between the look at a file and its check: the others open meanwhile, and
// the file comes late, checked, once the share answers.
TEST_F(FileOpenerCheckTest, ACheckThatHangsIsSetAside) {
    make_opener(0);
    std::atomic<bool> answer{false};
    opener_->set_check_start([&answer](const std::string& path) {
        while (path.find("dead") != std::string::npos && !answer) {
            g_usleep(1000);
        }
    });
    opener_->set_waits(5000, 300, 30);
    const std::string dead = write_file("dead.txt", 100);
    opener_->open_paths({dead, write_file("after.txt", 100)});
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(titles_, std::vector<std::string>{"after.txt"});
    EXPECT_TRUE(messages_.empty()) << "not silent for long enough to be told of";
    ASSERT_TRUE(pump_until([this] { return !messages_.empty(); }));
    EXPECT_EQ(messages_, std::vector<std::string>{vermilion::waiting_message({dead})});
    // The same file again waits for the same check.
    opener_->open_path(dead);
    opener_->open_path(write_file("third.txt", 100));
    ASSERT_TRUE(pump_until([this] { return titles_.size() == 2; }));
    answer = true;
    ASSERT_TRUE(pump_until([this] { return !opener_->waiting(); }));
    EXPECT_EQ(titles_.at(1), "third.txt");
    EXPECT_EQ(titles_.at(2), "dead.txt");
    EXPECT_TRUE(late_.at(2));
    EXPECT_EQ(errors_, 0);
}

// Alone, a check that hangs is told of after the longer wait only.
TEST_F(FileOpenerCheckTest, ACheckThatHangsAloneIsToldOfAndComesLate) {
    make_opener(0);
    std::atomic<bool> answer{false};
    opener_->set_check_start([&answer](const std::string&) {
        while (!answer) {
            g_usleep(1000);
        }
    });
    opener_->set_waits(5, 100, 5);
    const std::string dead = write_file("dead.txt", 100);
    opener_->open_path(dead);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1 && !messages_.empty(); }));
    EXPECT_EQ(messages_, std::vector<std::string>{vermilion::waiting_message({dead})});
    answer = true;
    ASSERT_TRUE(pump_until([this] { return idle_ == 2; }));
    EXPECT_EQ(titles_, std::vector<std::string>{"dead.txt"});
    EXPECT_EQ(late_, std::vector<bool>{true});
}

// A path that has a tab gets no look; when the tab is closed before its turn it gets one then, and
// a share that is silent by then holds nobody up.
TEST_F(FileOpenerCheckTest, ATabClosedBeforeItsTurnIsLookedAtThen) {
    make_opener(0);
    const auto share = std::make_shared<Share>();
    const std::string dead = write_file("dead.txt", 100);
    bool open = true;
    FileOpener::Callbacks callbacks{
        [](const std::string&) {}, [this](const std::string&, const std::string&) { ++errors_; },
        [&open, dead](const std::string& path) { return open && path == dead; },
        [this, &open](const std::string&, const std::string& title, const ScanResult&, bool) {
            titles_.push_back(title);
            open = false; // the tab of dead.txt closes while the first file opens
        },
        [this] { ++idle_; }};
    callbacks.is_open = [&open, dead](const std::string& path) { return open && path == dead; };
    opener_ = std::make_unique<FileOpener>(nullptr, callbacks);
    opener_->set_looker(dead_looker(share));
    opener_->set_waits(30, 60000);
    opener_->open_paths({write_file("a.txt", 100), dead, write_file("b.txt", 100)});
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(titles_, (std::vector<std::string>{"a.txt", "b.txt"}));
    share->answer = true;
    ASSERT_TRUE(pump_until([this] { return idle_ == 2; }));
    EXPECT_EQ(titles_, (std::vector<std::string>{"a.txt", "b.txt", "dead.txt"}));
    EXPECT_EQ(errors_, 0);
}

TEST_F(FileOpenerCheckTest, AnOpenerThatIsGoneIsNeverAnswered) {
    make_opener(0);
    const auto share = std::make_shared<Share>();
    opener_->set_looker([share](const std::string& path) { return share->look(path); });
    opener_->open_path(write_file("one.txt", 100));
    ASSERT_TRUE(pump_until([&share] { return share->looks == 1; }));
    opener_.reset();
    share->answer = true;
    const gint64 end = g_get_monotonic_time() + 100 * 1000;
    pump_until([end] { return g_get_monotonic_time() >= end; });
    EXPECT_TRUE(titles_.empty());
    EXPECT_EQ(errors_, 0);
    EXPECT_EQ(idle_, 0);
    EXPECT_TRUE(share->off_main);
}

TEST_F(FileOpenerCheckTest, WhatIsNotARegularFileIsRefusedAtOnce) {
    // LB-3: File > Open on a FIFO waited for ever. The path is looked at first, as the command
    // line does, and the next file of the queue still opens.
    const std::string pipe = (fs::path(root_) / "pipe").string();
    ASSERT_EQ(mkfifo(pipe.c_str(), 0600), 0);
    const std::string zero = (fs::path(root_) / "zero").string();
    ASSERT_EQ(symlink("/dev/zero", zero.c_str()), 0);
    const std::string folder = (fs::path(root_) / "folder").string();
    ASSERT_TRUE(fs::create_directory(folder));
    const std::string missing = (fs::path(root_) / "missing.txt").string();
    const std::string text = write_file("after.txt", 100);
    std::vector<std::string> messages;
    std::vector<std::string> errors;
    std::vector<std::string> opened;
    FileOpener opener(nullptr,
                      FileOpener::Callbacks{
                          [&messages](const std::string& message) { messages.push_back(message); },
                          [&errors](const std::string& message, const std::string& detail) {
                              errors.push_back(message + " / " + detail);
                          },
                          [](const std::string&) { return false; },
                          [&opened](const std::string&, const std::string& title, const ScanResult&,
                                    bool) { opened.push_back(title); },
                          [this] { ++idle_; }});
    opener.open_paths({pipe, zero, folder, missing, text});
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    ASSERT_GE(messages.size(), 4u);
    using vermilion_test::quoted;
    EXPECT_EQ(
        errors,
        (std::vector<std::string>{
            "Could not open " + quoted("pipe") + " / " + pipe + " is not a regular file",
            "Could not open " + quoted("zero") + " / " + zero + " is not a regular file",
            "Could not open " + quoted("folder") + " / " + folder + " is a directory, not a file",
            "Could not open " + quoted("missing.txt") + " / " + missing + " does not exist"}));
    EXPECT_EQ(std::vector<std::string>(messages.begin(), messages.begin() + 4),
              (std::vector<std::string>{"Could not open " + quoted("pipe") + ".",
                                        "Could not open " + quoted("zero") + ".",
                                        "Could not open " + quoted("folder") + ".",
                                        "Could not open " + quoted("missing.txt") + "."}));
    EXPECT_EQ(opened, std::vector<std::string>{"after.txt"});
    EXPECT_GT(opener.check_us(), 0);
}

// Step 10: whatever lies inside an encrypted project goes to the callback before any question,
// refusal or check (a file over the large-file limit, a FIFO, a missing name), and the next file
// still opens.
TEST_F(FileOpenerCheckTest, AFileInAnEncryptedProjectIsNeitherCheckedNorOpened) {
    const vermilion::EncryptedPlace place{"/home/tester/0f3a7c1e.madder", "0f3a7c1e"};
    ASSERT_TRUE(fs::create_directory(fs::path(root_) / "project"));
    const std::string large = write_file("project/large.txt", 2 * 1024 * 1024);
    const std::string pipe = (fs::path(root_) / "project/pipe").string();
    ASSERT_EQ(mkfifo(pipe.c_str(), 0600), 0);
    const std::string missing = (fs::path(root_) / "project/missing.txt").string();
    const std::string after = write_file("after.txt", 100);
    std::vector<std::string> handed;
    FileOpener::Callbacks callbacks{[](const std::string&) {},
                                    [this](const std::string&, const std::string&) { ++errors_; },
                                    [](const std::string&) { return false; },
                                    [this](const std::string&, const std::string& title,
                                           const ScanResult&, bool) { titles_.push_back(title); },
                                    [this] { ++idle_; },
                                    [&handed, place](const std::string& path,
                                                     const std::string& title,
                                                     const vermilion::EncryptedPlace& found) {
                                        EXPECT_EQ(found, place);
                                        handed.push_back(path + " " + title);
                                    }};
    opener_ = std::make_unique<FileOpener>(nullptr, callbacks);
    opener_->set_large_file_limit(1);
    int asked = 0;
    opener_->set_asker([&asked](const std::string&, const std::string&,
                                const std::vector<std::string>&,
                                std::function<void(int)>) { ++asked; });
    const std::string project = (fs::path(root_) / "project/").string();
    opener_->set_looker([project, place](const std::string& path) {
        vermilion::PathLook look = vermilion::look_at_path(path);
        if (path.rfind(project, 0) == 0) {
            look.place = place;
        }
        return look;
    });
    opener_->open_paths({large, pipe, missing, after});
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(handed, (std::vector<std::string>{large + " large.txt", pipe + " pipe",
                                                missing + " missing.txt"}));
    EXPECT_EQ(titles_, std::vector<std::string>{"after.txt"});
    EXPECT_EQ(errors_, 0);
    EXPECT_EQ(asked, 0);
}

// LB-42: a file of someone's own LUKS2 image, which another program opened, opens in a tab as any
// other: the image is mounted at the test's folder, on a fake /sys and mount table.
TEST_F(FileOpenerCheckTest, AFileInAnImageThatVermilionDidNotMakeOpens) {
    make_opener(0);
    const std::string path = write_file("Private/letter.txt", 100);
    const fs::path device = fs::path(root_) / "sys/dev/block/252:100";
    fs::create_directories(device / "dm");
    fs::create_directories(device / "slaves/loop0/loop");
    fs::create_directories(fs::path(root_) / "sys/block/loop0/loop");
    std::ofstream(device / "dev") << "252:100\n";
    std::ofstream(device / "dm/uuid") << "CRYPT-LUKS2-1a2b3c4d5b2d4e8f9a6c1d2e3f405162-luks-x\n";
    for (const char* loop : {"sys/dev/block/252:100/slaves/loop0", "sys/block/loop0"}) {
        std::ofstream(fs::path(root_) / loop / "loop/backing_file") << "/home/tester/private.img\n";
    }
    std::ofstream(fs::path(root_) / "mountinfo")
        << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 252:100 / " << root_
        << "/Private rw - ext4 /dev/dm-0 rw\n";
    const vermilion::KernelView kernel{root_ + "/sys", root_ + "/mountinfo"};
    opener_->set_looker(
        [kernel](const std::string& file) { return vermilion::look_at_path_in(file, kernel); });
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(titles_, std::vector<std::string>{"letter.txt"});
    EXPECT_EQ(errors_, 0);
}

} // namespace
