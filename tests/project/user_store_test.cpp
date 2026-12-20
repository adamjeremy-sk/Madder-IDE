// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for user.vpf on the disk: loaded, copied, damaged, someone else's, settled after a
// question, and saved, with the folder's .gitignore.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/result.h"
#include "project/project_folder.h"
#include "project/user_file.h"
#include "project/user_seal.h"
#include "project/user_store.h"
#include "project_test_util.h"

namespace {

using vermilion::LastGoodAnswer;
using vermilion::ProjectFolder;
using vermilion::Result;
using vermilion::Status;
using vermilion::UserFile;
using vermilion::UserLoad;
using vermilion::UserSettled;
using vermilion::UserState;

using Names = std::vector<std::string>;

const std::string kMine(32, 'a');
const std::string kTheirs(32, 'b');

UserFile user(const std::string& token, Names tabs) {
    UserFile file;
    file.token = token;
    file.tabs = std::move(tabs);
    return file;
}

std::string text(const std::string& token, Names tabs) {
    return vermilion::user_file_text(user(token, std::move(tabs))).value_or("");
}

const std::string kUnsealed = "<user format=\"1\"><tabs><tab>key</tab></tabs></user>";

// A file sealed with the person's number that fails its list.
std::string sealed_bad() {
    return vermilion::seal_text("<user format=\"1\" seal=\"" + std::string(64, '0') +
                                    "\"><tabs><tab>/x</tab></tabs></user>",
                                kMine);
}

class UserStore : public project_test::FolderTest {
protected:
    void SetUp() override {
        project_test::FolderTest::SetUp();
        make_folder("p/.vermilion");
        keep(".gitignore", "theirs to change\n");
    }

    // Writes `bytes` as the file `name` of the .vermilion folder.
    void keep(const std::string& name, const std::string& bytes) const {
        make_file("p/.vermilion/" + name, bytes);
    }

    std::string kept(const std::string& name) const { return text_of("p/.vermilion/" + name); }

    Names names() const { return names_in("p/.vermilion"); }

    ProjectFolder folder() const { return std::move(ProjectFolder::open(at("p"))).value(); }

    UserLoad load() const { return vermilion::load_user(folder(), kMine); }

    UserSettled settle(LastGoodAnswer answer) const {
        return vermilion::settle_user(folder(), load(), answer, kMine);
    }

    std::string save(const UserFile& file) const {
        const Status saved = vermilion::save_user(folder(), file);
        return saved.is_ok() ? std::string() : saved.error().message;
    }

    void lock_folder() const { ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0500), 0); }

    void unlock_folder() const { ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0700), 0); }
};

TEST_F(UserStore, AMissingFileStartsFreshWithNoQuestion) {
    keep(".user.vpf.bak", text(kMine, {"old"}));
    const UserLoad got = load();
    EXPECT_EQ(got.state, UserState::Fresh);
    EXPECT_FALSE(got.last_good.has_value());
    EXPECT_EQ(got.file, UserFile{});
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"old"}));
}

TEST_F(UserStore, AGoodFileIsLoadedAndCopied) {
    const std::string bytes = vermilion::seal_text(
        "<user  format='1' seal=\"" + std::string(64, '0') + "\"><tabs><tab>a</tab></tabs></user>",
        kMine);
    keep("user.vpf", bytes);
    keep(".user.vpf.bak", text(kMine, {"old"}));
    const UserLoad got = load();
    EXPECT_EQ(got.state, UserState::Loaded);
    EXPECT_EQ(got.file, user(kMine, {"a"}));
    EXPECT_EQ(got.backup_problem, "");
    EXPECT_EQ(kept(".user.vpf.bak"), bytes);
    EXPECT_EQ(mode_of("p/.vermilion/.user.vpf.bak"), 0600u);
}

TEST_F(UserStore, ACopyThatIsTheSameIsLeftAlone) {
    keep("user.vpf", text(kMine, {"a"}));
    keep(".user.vpf.bak", text(kMine, {"a"}));
    const auto before =
        std::filesystem::last_write_time(at("p/.vermilion/.user.vpf.bak")) - std::chrono::hours(1);
    std::filesystem::last_write_time(at("p/.vermilion/.user.vpf.bak"), before);
    EXPECT_EQ(load().state, UserState::Loaded);
    EXPECT_EQ(std::filesystem::last_write_time(at("p/.vermilion/.user.vpf.bak")), before);
}

TEST_F(UserStore, ADamagedFileOffersTheLastGoodCopy) {
    keep("user.vpf", "<user format=\"1\"><tabs>\n<tab>a</tab>");
    keep(".user.vpf.bak", text(kMine, {"old"}));
    struct timespec times[2] = {{1700000000, 0}, {1700000000, 0}};
    ASSERT_EQ(::utimensat(AT_FDCWD, at("p/.vermilion/.user.vpf.bak").c_str(), times, 0), 0);
    const UserLoad got = load();
    EXPECT_EQ(got.state, UserState::Damaged);
    EXPECT_EQ(got.message, "Could not read " + at("p/.vermilion/user.vpf") +
                               ": line 2, column 13: no element found");
    EXPECT_EQ(got.last_good, user(kMine, {"old"}));
    EXPECT_EQ(got.last_good_us, 1700000000000000);
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"old"}));
}

TEST_F(UserStore, AFileThatFailsItsListIsDamaged) {
    keep("user.vpf", sealed_bad());
    EXPECT_EQ(load().state, UserState::Damaged);
    EXPECT_FALSE(load().last_good.has_value());
}

// The last one is the person's own, with one letter changed outside Vermilion.
TEST_F(UserStore, AFileWithoutTheSealIsSomeoneElses) {
    keep(".user.vpf.bak", text(kMine, {"old"}));
    std::string changed = text(kMine, {"key"});
    changed.replace(changed.find("key"), 3, "kex");
    for (const std::string& bytes : {text(kTheirs, {"key"}), kUnsealed, changed}) {
        keep("user.vpf", bytes);
        const UserLoad got = load();
        EXPECT_EQ(got.state, UserState::Elsewhere) << bytes;
        EXPECT_EQ(got.file, UserFile{});
        EXPECT_EQ(got.last_good, user(kMine, {"old"}));
    }
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"old"}));
}

TEST_F(UserStore, ACopyThatFailsAnyCheckIsNotOffered) {
    keep("user.vpf", "damaged");
    for (const std::string& bytes :
         {text(kTheirs, {"key"}), kUnsealed, std::string("damaged too"), sealed_bad()}) {
        keep(".user.vpf.bak", bytes);
        EXPECT_FALSE(load().last_good.has_value()) << bytes;
    }
    make_file("good", text(kMine, {"a"}));
    std::filesystem::remove(at("p/.vermilion/.user.vpf.bak"));
    make_link("p/.vermilion/.user.vpf.bak", at("good"));
    EXPECT_FALSE(load().last_good.has_value());
}

TEST_F(UserStore, ALinkedFileIsDamagedAndNeverQuoted) {
    make_file("id_rsa", "PRIVATE KEY");
    make_link("p/.vermilion/user.vpf", at("id_rsa"));
    const UserLoad got = load();
    EXPECT_EQ(got.state, UserState::Damaged);
    EXPECT_EQ(got.message, "Could not read " + at("p/.vermilion/user.vpf") + ": link not allowed");
    EXPECT_EQ(settle(LastGoodAnswer::StartFresh).problem, "");
    EXPECT_EQ(text_of("id_rsa"), "PRIVATE KEY");
    EXPECT_EQ(kept("user.vpf"), text(kMine, {}));
    EXPECT_TRUE(is_link("p/.vermilion/user.vpf.bad"));
}

TEST_F(UserStore, TheLastGoodCopyIsUsedAndTheBadFileKept) {
    keep("user.vpf", "damaged");
    keep("user.vpf.bad", "an older one");
    keep(".user.vpf.bak", text(kMine, {"old"}));
    const UserSettled got = settle(LastGoodAnswer::UseCopy);
    EXPECT_EQ(got.problem, "");
    EXPECT_EQ(got.file, user(kMine, {"old"}));
    EXPECT_EQ(kept("user.vpf"), text(kMine, {"old"}));
    EXPECT_EQ(kept("user.vpf.bad"), "damaged");
    EXPECT_EQ(load().state, UserState::Loaded);
}

TEST_F(UserStore, StartingFreshKeepsTheBadFileAndTheCopy) {
    keep("user.vpf", "damaged");
    keep(".user.vpf.bak", text(kMine, {"old"}));
    const UserSettled got = settle(LastGoodAnswer::StartFresh);
    EXPECT_EQ(got.problem, "");
    EXPECT_EQ(got.file, user(kMine, {}));
    EXPECT_EQ(kept("user.vpf"), text(kMine, {}));
    EXPECT_EQ(kept("user.vpf.bad"), "damaged");
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"old"}));
}

TEST_F(UserStore, WithoutACopyTheAnswerIsFresh) {
    keep("user.vpf", "damaged");
    EXPECT_EQ(settle(LastGoodAnswer::UseCopy).file, user(kMine, {}));
    EXPECT_EQ(kept("user.vpf.bad"), "damaged");
}

TEST_F(UserStore, SomeoneElsesFileIsKeptAsTheBadOne) {
    keep("user.vpf", text(kTheirs, {"key"}));
    EXPECT_EQ(settle(LastGoodAnswer::StartFresh).file, user(kMine, {}));
    EXPECT_EQ(kept("user.vpf"), text(kMine, {}));
    EXPECT_EQ(kept("user.vpf.bad"), text(kTheirs, {"key"}));
    EXPECT_EQ(names(), (Names{".gitignore", "user.vpf", "user.vpf.bad"}));
}

TEST_F(UserStore, AGoodFileNeedsNoAnswer) {
    keep("user.vpf", text(kMine, {"a"}));
    EXPECT_EQ(settle(LastGoodAnswer::StartFresh).file, user(kMine, {"a"}));
    EXPECT_EQ(kept("user.vpf"), text(kMine, {"a"}));
    std::filesystem::remove(at("p/.vermilion/user.vpf"));
    EXPECT_EQ(settle(LastGoodAnswer::UseCopy).file, user(kMine, {}));
    EXPECT_EQ(names(), (Names{".gitignore", ".user.vpf.bak"}));
}

TEST_F(UserStore, SavingWritesTheFileThenItsCopy) {
    EXPECT_EQ(save(user(kMine, {"a", "/outside"})), "");
    EXPECT_EQ(kept("user.vpf"), text(kMine, {"a"}));
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"a"}));
    EXPECT_EQ(mode_of("p/.vermilion/user.vpf"), 0600u);
    EXPECT_EQ(names(), (Names{".gitignore", ".user.vpf.bak", "user.vpf"}));
    EXPECT_EQ(load().file, user(kMine, {"a"}));
}

TEST_F(UserStore, ASaveThatFailsLeavesBothFiles) {
    keep("user.vpf", text(kMine, {"old"}));
    keep(".user.vpf.bak", text(kMine, {"older"}));
    EXPECT_EQ(save(user("", {"new"})),
              "Could not write " + at("p/.vermilion/user.vpf") + ": not a project's number");
    const std::string message =
        with_small_files(1024, [this] { return save(user(kMine, Names(100, "a/new/tab.cpp"))); });
    EXPECT_EQ(message, "Could not write " + at("p/.vermilion/user.vpf") + ": File too large");
    EXPECT_EQ(kept("user.vpf"), text(kMine, {"old"}));
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"older"}));
}

TEST_F(UserStore, AFullDiskWhileSettlingLosesNothing) {
    const std::string old = text(kMine, Names(100, "old/tab.cpp"));
    keep("user.vpf", "damaged");
    keep(".user.vpf.bak", old);
    const UserSettled got =
        with_small_files(1024, [this] { return settle(LastGoodAnswer::UseCopy); });
    EXPECT_EQ(got.problem, "Could not write " + at("p/.vermilion/user.vpf") + ": File too large");
    EXPECT_EQ(got.file.tabs.size(), 100u);
    EXPECT_EQ(names(), (Names{".gitignore", ".user.vpf.bak", "user.vpf"}));
    const UserLoad again = load();
    EXPECT_EQ(again.state, UserState::Damaged);
    ASSERT_TRUE(again.last_good.has_value());
    EXPECT_EQ(again.last_good->tabs.size(), 100u);
}

// A repository can hold folders by the names of the personal files.
TEST_F(UserStore, PlantedFoldersNeverStopASave) {
    make_file("p/.vermilion/user.vpf/k", "1");
    make_file("p/.vermilion/.user.vpf.bak/k", "2");
    make_file("p/.vermilion/user.vpf.bad/k", "3");
    const UserLoad got = load();
    EXPECT_EQ(got.state, UserState::Damaged);
    EXPECT_EQ(got.message, "Could not read " + at("p/.vermilion/user.vpf") + ": Is a directory");
    EXPECT_EQ(settle(LastGoodAnswer::StartFresh).problem, "");
    EXPECT_EQ(kept("user.vpf"), text(kMine, {}));
    EXPECT_EQ(save(user(kMine, {"a"})), "");
    EXPECT_EQ(kept("user.vpf"), text(kMine, {"a"}));
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"a"}));
    EXPECT_EQ(names(), (Names{".gitignore", ".user.vpf.bak", "user.vpf", "user.vpf.bad",
                              "user.vpf.bad.1", "user.vpf.bad.2"}));
}

TEST_F(UserStore, AFolderInPlaceOfTheFileIsMovedAsideAtASave) {
    make_file("p/.vermilion/user.vpf/k", "1");
    EXPECT_EQ(save(user(kMine, {"a"})), "");
    EXPECT_EQ(kept("user.vpf"), text(kMine, {"a"}));
    EXPECT_EQ(kept(".user.vpf.bak"), text(kMine, {"a"}));
    EXPECT_EQ(kept("user.vpf.bad/k"), "1");
}

TEST_F(UserStore, ADamagedFileIsKeptBesideAPlantedFolder) {
    keep("user.vpf", "damaged");
    make_file("p/.vermilion/user.vpf.bad/k", "3");
    EXPECT_EQ(settle(LastGoodAnswer::StartFresh).problem, "");
    EXPECT_EQ(kept("user.vpf.bad.1"), "damaged");
}

TEST_F(UserStore, TheIgnoreFileComesBeforeAnyPersonalFile) {
    std::filesystem::remove(at("p/.vermilion/.gitignore"));
    const std::string message = with_small_files(8, [this] { return save(user(kMine, {"a"})); });
    EXPECT_EQ(message, "Could not write " + at("p/.vermilion/.gitignore") + ": File too large");
    EXPECT_TRUE(names().empty());
}

TEST_F(UserStore, ALinkAsTheIgnoreFileIsLeftAlone) {
    std::filesystem::remove(at("p/.vermilion/.gitignore"));
    make_link("p/.vermilion/.gitignore", at("gone"));
    EXPECT_EQ(save(user(kMine, {"a"})), "");
    EXPECT_TRUE(is_link("p/.vermilion/.gitignore"));
    EXPECT_EQ(text_of("gone"), "<none>");
}

TEST_F(UserStore, ACopyThatCannotBeMadeIsToldAndChangesNothingElse) {
    keep("user.vpf", text(kMine, Names(100, "a/tab.cpp")));
    const UserLoad got = with_small_files(1024, [this] { return load(); });
    EXPECT_EQ(got.state, UserState::Loaded);
    EXPECT_EQ(got.file.tabs.size(), 100u);
    EXPECT_EQ(got.backup_problem,
              "Could not write " + at("p/.vermilion/.user.vpf.bak") + ": File too large");
    EXPECT_EQ(names(), (Names{".gitignore", "user.vpf"}));
}

TEST_F(UserStore, TheIgnoreFileIsWrittenOnlyWhenItIsGone) {
    EXPECT_EQ(save(user(kMine, {})), "");
    EXPECT_EQ(kept(".gitignore"), "theirs to change\n");
    std::filesystem::remove(at("p/.vermilion/.gitignore"));
    EXPECT_EQ(save(user(kMine, {})), "");
    EXPECT_EQ(kept(".gitignore"), "/*\n!/.gitignore\n!/project.vpf\n!/dictionary.txt\n");
    std::filesystem::remove(at("p/.vermilion/.gitignore"));
    std::filesystem::remove(at("p/.vermilion/.user.vpf.bak"));
    EXPECT_EQ(load().state, UserState::Loaded);
    EXPECT_EQ(names(), (Names{".gitignore", ".user.vpf.bak", "user.vpf"}));
}

TEST_F(UserStore, AReadOnlyFolderIsReadAndNeverWritten) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root writes everywhere";
    }
    keep("user.vpf", text(kMine, {"a"}));
    lock_folder();
    const UserLoad got = load();
    EXPECT_EQ(got.file, user(kMine, {"a"}));
    EXPECT_EQ(got.backup_problem, "");
    EXPECT_EQ(save(user(kMine, {"b"})),
              "Could not write " + at("p/.vermilion/user.vpf") + ": Permission denied");
    unlock_folder();
    keep("user.vpf", "damaged");
    keep(".user.vpf.bak", text(kMine, {"old"}));
    lock_folder();
    const UserSettled settled = settle(LastGoodAnswer::UseCopy);
    EXPECT_EQ(settled.file, user(kMine, {"old"}));
    EXPECT_EQ(settled.problem, "");
    unlock_folder();
    EXPECT_EQ(kept("user.vpf"), "damaged");
}

} // namespace
