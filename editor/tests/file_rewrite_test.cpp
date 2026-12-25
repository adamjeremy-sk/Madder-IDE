// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for rewrite_file(): the text written again, the mode and the symbolic links kept (LB-8).

#include "core/file_rewrite.h"

#include <gtest/gtest.h>

#include <glib.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "core/result.h"

namespace {

namespace fs = std::filesystem;

using vermilion::rewrite_file;
using vermilion::Status;

// Sets the umask for one test and puts the old one back.
class UmaskFor {
public:
    explicit UmaskFor(mode_t mask) : old_(umask(mask)) {}
    ~UmaskFor() { umask(old_); }
    UmaskFor(const UmaskFor&) = delete;
    UmaskFor& operator=(const UmaskFor&) = delete;

private:
    mode_t old_;
};

// Each test gets its own empty folder, removed afterwards.
class RewriteFile : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-rewrite-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        root_ = made;
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove_all(root_, ec);
    }

    std::string at(const std::string& name) const { return root_ + "/" + name; }

    // Writes `text` as the file at `path` and gives it the permission bits `mode`.
    static void put(const std::string& path, const std::string& text, int mode) {
        {
            std::ofstream out(path, std::ios::binary);
            out << text;
        }
        std::error_code ec;
        fs::permissions(path, static_cast<fs::perms>(mode), fs::perm_options::replace, ec);
        ASSERT_FALSE(ec) << path;
    }

    // Makes a symbolic link at `path` that holds `target`.
    static void link(const std::string& target, const std::string& path) {
        std::error_code ec;
        fs::create_symlink(target, path, ec);
        ASSERT_FALSE(ec) << path;
    }

    static std::string text(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream all;
        all << in.rdbuf();
        return all.str();
    }

    // The permission bits of the file at `path`, through any link.
    static int mode_of(const std::string& path) {
        std::error_code ec;
        return static_cast<int>(fs::status(path, ec).permissions() & fs::perms::all);
    }

    static bool is_link(const std::string& path) {
        std::error_code ec;
        return fs::is_symlink(fs::symlink_status(path, ec));
    }

    // What the link at `path` holds; empty when it is no link.
    static std::string link_text(const std::string& path) {
        std::error_code ec;
        return fs::read_symlink(path, ec).string();
    }

    // The names in `folder`, in byte order.
    static std::vector<std::string> names(const std::string& folder) {
        std::vector<std::string> found;
        std::error_code ec;
        for (const fs::directory_entry& entry : fs::directory_iterator(folder, ec)) {
            found.push_back(entry.path().filename().string());
        }
        std::sort(found.begin(), found.end());
        return found;
    }

    std::string root_;
};

} // namespace

TEST_F(RewriteFile, ANewFileGetsTheModeGioGives) {
    const UmaskFor umask_for(022);
    const std::string path = at("mimeapps.list");
    const Status written = rewrite_file(path, "[Default Applications]\n");
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_EQ(text(path), "[Default Applications]\n");
    EXPECT_EQ(mode_of(path), 0644);
    EXPECT_FALSE(is_link(path));
}

TEST_F(RewriteFile, APrivateFileStaysPrivate) {
    const UmaskFor umask_for(022);
    const std::string path = at("mimeapps.list");
    put(path, "old text\n", 0600);
    const std::string contents("new\0text\n", 9);
    const Status written = rewrite_file(path, contents);
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_EQ(text(path), contents);
    EXPECT_EQ(mode_of(path), 0600);
    EXPECT_EQ(names(root_), std::vector<std::string>{"mimeapps.list"});
}

TEST_F(RewriteFile, AModeTheUmaskWouldNarrowIsKept) {
    const UmaskFor umask_for(022);
    const std::string path = at("shared.list");
    put(path, "old\n", 0664);
    ASSERT_TRUE(rewrite_file(path, "new\n"));
    EXPECT_EQ(text(path), "new\n");
    EXPECT_EQ(mode_of(path), 0664);
}

TEST_F(RewriteFile, TheFileIsReplacedWholeNotRewrittenInPlace) {
    // A second hard link still holds the old text: the new text went to a new file, renamed over
    // the old name, so a reader never sees half of it.
    const std::string path = at("mimeapps.list");
    put(path, "old\n", 0644);
    std::error_code ec;
    fs::create_hard_link(path, at("old-copy"), ec);
    ASSERT_FALSE(ec);
    ASSERT_TRUE(rewrite_file(path, "new\n"));
    EXPECT_EQ(text(path), "new\n");
    EXPECT_EQ(text(at("old-copy")), "old\n");
}

TEST_F(RewriteFile, AnEmptyTextEmptiesTheFile) {
    const std::string path = at("mimeapps.list");
    put(path, "old\n", 0640);
    ASSERT_TRUE(rewrite_file(path, ""));
    EXPECT_EQ(text(path), "");
    EXPECT_EQ(mode_of(path), 0640);
}

TEST_F(RewriteFile, ALinkStaysAndTheFileItLeadsToIsWritten) {
    // A dotfile manager's layout: ~/.config/mimeapps.list -> ../dotfiles/mimeapps.list.
    fs::create_directory(at("config"));
    fs::create_directory(at("dotfiles"));
    const std::string kept = at("dotfiles/mimeapps.list");
    put(kept, "old\n", 0600);
    const std::string path = at("config/mimeapps.list");
    link("../dotfiles/mimeapps.list", path);
    const Status written = rewrite_file(path, "new\n");
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_TRUE(is_link(path));
    EXPECT_EQ(link_text(path), "../dotfiles/mimeapps.list");
    EXPECT_EQ(text(kept), "new\n");
    EXPECT_EQ(mode_of(kept), 0600);
    EXPECT_EQ(names(at("config")), std::vector<std::string>{"mimeapps.list"});
    EXPECT_EQ(names(at("dotfiles")), std::vector<std::string>{"mimeapps.list"});
}

TEST_F(RewriteFile, AChainOfLinksIsFollowed) {
    fs::create_directory(at("deep"));
    const std::string end = at("deep/end.list");
    put(end, "old\n", 0640);
    link("end.list", at("deep/middle"));
    link(at("deep/middle"), at("start"));
    ASSERT_TRUE(rewrite_file(at("start"), "new\n"));
    EXPECT_EQ(link_text(at("start")), at("deep/middle"));
    EXPECT_EQ(link_text(at("deep/middle")), "end.list");
    EXPECT_EQ(text(end), "new\n");
    EXPECT_EQ(mode_of(end), 0640);
}

TEST_F(RewriteFile, ALinkWhoseFileIsMissingMakesThatFile) {
    const UmaskFor umask_for(022);
    const std::string path = at("mimeapps.list");
    link("made.list", path);
    ASSERT_TRUE(rewrite_file(path, "new\n"));
    EXPECT_TRUE(is_link(path));
    EXPECT_EQ(text(at("made.list")), "new\n");
    EXPECT_EQ(mode_of(at("made.list")), 0644);
}

TEST_F(RewriteFile, TheEndOfALinkIsFoundAndNothingIsWritten) {
    put(at("end.list"), "old\n", 0644);
    link("end.list", at("middle"));
    link(at("middle"), at("start"));
    link("missing", at("loose"));
    link("round", at("round"));
    EXPECT_EQ(vermilion::link_target(at("end.list")).value(), at("end.list"));
    EXPECT_EQ(vermilion::link_target(at("start")).value(), at("end.list"));
    EXPECT_EQ(vermilion::link_target(at("loose")).value(), at("missing"));
    EXPECT_EQ(vermilion::link_target(at("nothing")).value(), at("nothing"));
    EXPECT_FALSE(vermilion::link_target(at("round")));
    EXPECT_FALSE(fs::exists(at("missing")));
}

// A release folder reached by a link, whose file leads to one that every release shares: ".." is
// read from where the link leads, not from the text of the path.
TEST_F(RewriteFile, DotsAfterALinkedFolderAreReadFromWhereItLeads) {
    fs::create_directories(at("app/releases/42"));
    fs::create_directories(at("app/shared"));
    fs::create_directories(at("shared"));
    std::ofstream(at("app/shared/config.yml")) << "right";
    std::ofstream(at("shared/config.yml")) << "somebody else's";
    link("releases/42", at("app/current"));
    link("../../shared/config.yml", at("app/releases/42/config.yml"));
    const std::string end = vermilion::link_target(at("app/current/config.yml")).value();
    EXPECT_EQ(end, fs::canonical(at("app/shared/config.yml")).string());
    ASSERT_TRUE(rewrite_file(at("app/current/config.yml"), "new").is_ok());
    EXPECT_EQ(text(at("app/shared/config.yml")), "new");
    EXPECT_EQ(text(at("shared/config.yml")), "somebody else's");
    EXPECT_TRUE(is_link(at("app/current/config.yml")));
}

TEST_F(RewriteFile, ALinkIntoAFolderThatIsNotThereIsAnError) {
    link("gone/file.list", at("loose"));
    EXPECT_FALSE(vermilion::link_target(at("loose")));
    EXPECT_FALSE(rewrite_file(at("loose"), "new").is_ok());
}

TEST_F(RewriteFile, FortyLinksAreFollowedAndNoMore) {
    put(at("end.list"), "old\n", 0644);
    link("end.list", at("l1"));
    for (int i = 2; i <= vermilion::kMaxLinksFollowed + 1; ++i) {
        link("l" + std::to_string(i - 1), at("l" + std::to_string(i)));
    }
    ASSERT_EQ(vermilion::kMaxLinksFollowed, 40);
    EXPECT_TRUE(rewrite_file(at("l40"), "forty\n"));
    EXPECT_EQ(text(at("end.list")), "forty\n");
    EXPECT_FALSE(rewrite_file(at("l41"), "forty-one\n"));
    EXPECT_EQ(text(at("end.list")), "forty\n");
    EXPECT_TRUE(is_link(at("l41")));
}

TEST_F(RewriteFile, LinksThatGoRoundAreAnError) {
    link("b", at("a"));
    link("a", at("b"));
    const Status written = rewrite_file(at("a"), "new\n");
    ASSERT_FALSE(written);
    EXPECT_NE(written.error().message.find("symbolic links"), std::string::npos);
    EXPECT_EQ(link_text(at("a")), "b");
    EXPECT_EQ(link_text(at("b")), "a");
    EXPECT_EQ(names(root_), (std::vector<std::string>{"a", "b"}));
}

TEST_F(RewriteFile, AFolderIsNotWritten) {
    fs::create_directory(at("mimeapps.list"));
    const Status written = rewrite_file(at("mimeapps.list"), "new\n");
    ASSERT_FALSE(written);
    EXPECT_NE(written.error().message.find("is not a regular file"), std::string::npos);
    EXPECT_TRUE(fs::is_directory(at("mimeapps.list")));
    EXPECT_TRUE(names(at("mimeapps.list")).empty());
    link("mimeapps.list", at("to-folder"));
    EXPECT_FALSE(rewrite_file(at("to-folder"), "new\n"));
    EXPECT_TRUE(is_link(at("to-folder")));
}

TEST_F(RewriteFile, AFifoIsNotWritten) {
    const std::string path = at("mimeapps.list");
    ASSERT_EQ(mkfifo(path.c_str(), 0600), 0);
    const Status written = rewrite_file(path, "new\n");
    ASSERT_FALSE(written);
    EXPECT_NE(written.error().message.find("is not a regular file"), std::string::npos);
    std::error_code ec;
    EXPECT_TRUE(fs::is_fifo(fs::symlink_status(path, ec)));
    EXPECT_EQ(names(root_), std::vector<std::string>{"mimeapps.list"});
}

TEST_F(RewriteFile, AMissingFolderIsAnError) {
    const Status written = rewrite_file(at("missing/mimeapps.list"), "new\n");
    ASSERT_FALSE(written);
    EXPECT_FALSE(written.error().message.empty());
    EXPECT_TRUE(names(root_).empty());
}
