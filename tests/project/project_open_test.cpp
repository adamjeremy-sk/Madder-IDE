// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for projects made, checked and opened: new ones, moved and copied ones, a stranger's, and
// those in a folder that cannot be written.

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "core/result.h"
#include "project/project_folder.h"
#include "project/project_list.h"
#include "project/project_open.h"
#include "project/project_token.h"
#include "project_test_util.h"

namespace {

using vermilion::OpenedProject;
using vermilion::ProjectFile;
using vermilion::ProjectFolder;
using vermilion::ProjectList;
using vermilion::Result;
using vermilion::Status;
using vermilion::UserFile;
using vermilion::UserState;

using Names = std::vector<std::string>;

bool no_bytes(unsigned char*, std::size_t) {
    return false;
}

class ProjectOpen : public project_test::FolderTest {
protected:
    // Makes the folder `name` a project called after it.
    void make_project(const std::string& name) const {
        make_folder(name);
        const Status made = vermilion::create_project(at(name), "The " + name);
        ASSERT_TRUE(made.is_ok()) << made.error().message;
    }

    // Opens the project in `name`, which must open.
    OpenedProject open(const std::string& name) {
        Result<OpenedProject> got =
            vermilion::open_project(at(name), list_, vermilion::system_key_sources());
        EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
        return got.is_ok() ? std::move(got).value() : OpenedProject{};
    }

    // The message the project in `name` fails to open with.
    std::string failure(const std::string& name) {
        const Result<OpenedProject> got =
            vermilion::open_project(at(name), list_, vermilion::system_key_sources());
        return got.is_ok() ? std::string("opened") : got.error().message;
    }

    // Closes a project opened in `name` with one tab.
    void close(const std::string& name, const OpenedProject& project,
               const std::string& tab) const {
        UserFile file;
        file.token = project.token;
        file.tabs = {tab};
        ASSERT_TRUE(
            vermilion::save_user(std::move(ProjectFolder::open(at(name))).value(), file).is_ok());
    }

    void rename(const std::string& from, const std::string& to) const {
        std::filesystem::rename(at(from), at(to));
    }

    // The paths of the list, in its order.
    Names listed() const {
        Names paths;
        for (const auto& entry : list_.entries()) {
            paths.push_back(entry.path);
        }
        return paths;
    }

    ProjectList list_;
};

TEST_F(ProjectOpen, CreateMakesTheTwoSharedFiles) {
    make_file("p/main.cpp", "x");
    const mode_t before = ::umask(022);
    const Status made = vermilion::create_project(at("p"), "WeatherAPP");
    ::umask(before);
    ASSERT_TRUE(made.is_ok());
    EXPECT_EQ(mode_of("p/.vermilion/.gitignore"), 0644u);
    EXPECT_EQ(mode_of("p/.vermilion/project.vpf"), 0644u);
    EXPECT_EQ(names_in("p/.vermilion"), (Names{".gitignore", "project.vpf"}));
    EXPECT_EQ(text_of("p/.vermilion/.gitignore"),
              "/*\n!/.gitignore\n!/project.vpf\n!/dictionary.txt\n");
    EXPECT_EQ(vermilion::check_project(at("p")).value().name, "WeatherAPP");
    EXPECT_EQ(text_of("p/main.cpp"), "x");
}

TEST_F(ProjectOpen, CreateNeverReplacesAProject) {
    make_project("p");
    const std::string before = text_of("p/.vermilion/project.vpf");
    std::filesystem::remove(at("p/.vermilion/.gitignore"));
    const Status again = vermilion::create_project(at("p"), "Other");
    ASSERT_FALSE(again.is_ok());
    EXPECT_EQ(again.error().message,
              "Could not write " + at("p/.vermilion/project.vpf") + ": File exists");
    EXPECT_EQ(text_of("p/.vermilion/project.vpf"), before);
    EXPECT_EQ(names_in("p/.vermilion"), Names{"project.vpf"});
}

// A folder is a project only once its .gitignore is there.
TEST_F(ProjectOpen, CreateWritesProjectVpfLast) {
    make_folder("p");
    const Status made =
        with_small_files(8, [this] { return vermilion::create_project(at("p"), "A"); });
    ASSERT_FALSE(made.is_ok());
    EXPECT_EQ(made.error().message,
              "Could not write " + at("p/.vermilion/.gitignore") + ": File too large");
    EXPECT_TRUE(names_in("p/.vermilion").empty());
}

TEST_F(ProjectOpen, CreateRefusesABadNameAndWritesNothing) {
    make_folder("p");
    for (const char* name : {"", " a", "a\nb"}) {
        const Status made = vermilion::create_project(at("p"), name);
        ASSERT_FALSE(made.is_ok());
        EXPECT_EQ(made.error().message, "not a project name");
    }
    EXPECT_TRUE(names_in("p").empty());
}

TEST_F(ProjectOpen, CreateInAFolderThatCannotBeWritten) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root writes everywhere";
    }
    make_folder("p");
    ASSERT_EQ(::chmod(at("p").c_str(), 0500), 0);
    const Status made = vermilion::create_project(at("p"), "A");
    ASSERT_EQ(::chmod(at("p").c_str(), 0700), 0);
    ASSERT_FALSE(made.is_ok());
    EXPECT_EQ(made.error().message,
              "Could not write " + at("p/.vermilion") + ": Permission denied");
}

TEST_F(ProjectOpen, CheckNamesWhatIsWrong) {
    make_folder("none");
    make_folder("empty/.vermilion");
    make_file("bad/.vermilion/project.vpf", "<project format=\"1\">\n<<<<<<< HEAD");
    make_file("secret", "PRIVATE KEY");
    make_folder("linked/.vermilion");
    make_link("linked/.vermilion/project.vpf", at("secret"));
    const auto message = [this](const std::string& name) {
        const Result<ProjectFile> got = vermilion::check_project(at(name));
        EXPECT_EQ(failure(name), got.error().message);
        return got.error().message;
    };
    EXPECT_EQ(message("none"),
              "Could not read " + at("none/.vermilion") + ": No such file or directory");
    EXPECT_EQ(message("empty"), "Could not read " + at("empty/.vermilion/project.vpf") +
                                    ": No such file or directory");
    EXPECT_EQ(message("bad"), "Could not read " + at("bad/.vermilion/project.vpf") +
                                  ": line 2, column 2: not well-formed (invalid token)");
    EXPECT_EQ(message("linked"),
              "Could not read " + at("linked/.vermilion/project.vpf") + ": link not allowed");
    EXPECT_TRUE(list_.entries().empty());
}

TEST_F(ProjectOpen, AProjectComesBackAsItWasClosed) {
    make_project("p");
    make_project("q");
    const OpenedProject first = open("p");
    EXPECT_EQ(first.path, at("p"));
    EXPECT_EQ(first.file.name, "The p");
    EXPECT_TRUE(vermilion::is_project_token(first.token));
    EXPECT_TRUE(first.keeps);
    EXPECT_EQ(first.user.state, UserState::Fresh);
    EXPECT_EQ(names_in("p/.vermilion"), (Names{".gitignore", "project.vpf"}));
    close("p", first, "a.cpp");

    EXPECT_NE(open("q").token, first.token);
    EXPECT_EQ(listed(), (Names{at("q"), at("p")}));
    const OpenedProject again = open("p");
    EXPECT_EQ(again.token, first.token);
    EXPECT_EQ(again.user.state, UserState::Loaded);
    EXPECT_EQ(again.user.file.tabs, Names{"a.cpp"});
    EXPECT_EQ(again.moved_from, "");
    EXPECT_EQ(listed(), (Names{at("p"), at("q")}));
}

TEST_F(ProjectOpen, TheListTakesTheNameOfTheLastOpening) {
    make_project("p");
    open("p");
    make_file("p/.vermilion/project.vpf", "<project format=\"3\"><name>New</name><x/></project>");
    const OpenedProject got = open("p");
    EXPECT_TRUE(got.file.newer);
    EXPECT_EQ(list_.entries()[0].name, "New");
    EXPECT_EQ(list_.entries().size(), 1u);
}

TEST_F(ProjectOpen, AMovedProjectKeepsItsTabs) {
    make_project("p");
    make_project("q");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    open("q");
    rename("p", "moved");
    const OpenedProject got = open("moved");
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(got.moved_from, at("p"));
    EXPECT_EQ(got.user.file.tabs, Names{"a.cpp"});
    EXPECT_EQ(listed(), (Names{at("moved"), at("q")}));
}

// A checkout of the same repository can have its user.vpf put into this one by git, and be deleted
// afterwards: that is no move, and this project's own tabs are offered.
TEST_F(ProjectOpen, AnotherProjectsFileNeverTakesThisOneOver) {
    make_project("p");
    make_project("q");
    const OpenedProject p = open("p");
    close("p", p, "p.cpp");
    close("q", open("q"), "q.cpp");
    std::filesystem::rename(at("q/.vermilion/user.vpf"), at("p/.vermilion/user.vpf"));
    std::filesystem::remove_all(at("q"));
    const OpenedProject got = open("p");
    EXPECT_EQ(got.token, p.token);
    EXPECT_EQ(got.moved_from, "");
    EXPECT_EQ(got.user.state, UserState::Elsewhere);
    ASSERT_TRUE(got.user.last_good.has_value());
    EXPECT_EQ(got.user.last_good->tabs, Names{"p.cpp"});
    EXPECT_EQ(listed(), (Names{at("p"), at("q")}));
}

TEST_F(ProjectOpen, AMovedProjectWithALinkInItsOldPlaceKeepsItsTabs) {
    make_project("p");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    rename("p", "moved");
    make_link("p", at("moved"));
    const OpenedProject got = open("p");
    EXPECT_EQ(got.path, at("moved"));
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(got.moved_from, at("p"));
    EXPECT_EQ(got.user.file.tabs, Names{"a.cpp"});
    EXPECT_EQ(listed(), Names{at("moved")});
}

// A repository can ship a user.vpf that a checkout puts in place of the person's own.
TEST_F(ProjectOpen, AMovedProjectIsKnownThroughAStrangersFile) {
    make_project("p");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    UserFile theirs;
    theirs.token = std::string(32, 'b');
    make_file("p/.vermilion/user.vpf", vermilion::user_file_text(theirs).value());
    rename("p", "moved");
    const OpenedProject got = open("moved");
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(got.user.state, UserState::Elsewhere);
    ASSERT_TRUE(got.user.last_good.has_value());
    EXPECT_EQ(got.user.last_good->tabs, Names{"a.cpp"});
}

TEST_F(ProjectOpen, TheFilesOwnNumberComesBeforeItsCopys) {
    make_project("p");
    make_project("q");
    const OpenedProject p = open("p");
    close("p", p, "p.cpp");
    const OpenedProject q = open("q");
    close("q", q, "q.cpp");
    rename("p", "moved");
    std::filesystem::rename(at("q/.vermilion/.user.vpf.bak"), at("moved/.vermilion/.user.vpf.bak"));
    std::filesystem::remove_all(at("q"));
    EXPECT_EQ(open("moved").token, p.token);
}

// The old place cannot be looked at, so the project may be there still: this one is a copy.
TEST_F(ProjectOpen, ACopyNeverTakesTheNumberOfAProjectOutOfSight) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root looks everywhere";
    }
    make_project("locked/p");
    const OpenedProject first = open("locked/p");
    close("locked/p", first, "a.cpp");
    std::filesystem::copy(at("locked/p"), at("copy"), std::filesystem::copy_options::recursive);
    ASSERT_EQ(::chmod(at("locked").c_str(), 0), 0);
    const OpenedProject got = open("copy");
    ASSERT_EQ(::chmod(at("locked").c_str(), 0700), 0);
    EXPECT_NE(got.token, first.token);
    EXPECT_EQ(listed(), (Names{at("copy"), at("locked/p")}));
}

TEST_F(ProjectOpen, AMovedProjectIsKnownByItsLastGoodCopyToo) {
    make_project("p");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    make_file("p/.vermilion/user.vpf", "damaged");
    rename("p", "moved");
    const OpenedProject got = open("moved");
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(got.user.state, UserState::Damaged);
    ASSERT_TRUE(got.user.last_good.has_value());
    EXPECT_EQ(got.user.last_good->tabs, Names{"a.cpp"});
}

TEST_F(ProjectOpen, AProjectMovedOntoAnotherOnesPlaceKeepsItsOwnTabs) {
    make_project("p");
    make_project("q");
    const OpenedProject p = open("p");
    close("p", p, "p.cpp");
    const OpenedProject q = open("q");
    close("q", q, "q.cpp");
    std::filesystem::remove_all(at("p"));
    rename("q", "p");
    const OpenedProject got = open("p");
    EXPECT_EQ(got.token, q.token);
    EXPECT_EQ(got.moved_from, at("q"));
    EXPECT_EQ(got.user.file.tabs, Names{"q.cpp"});
    EXPECT_EQ(listed(), Names{at("p")});
}

TEST_F(ProjectOpen, ACopyStartsFreshWithANumberOfItsOwn) {
    make_project("p");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    std::filesystem::copy(at("p"), at("copy"), std::filesystem::copy_options::recursive);
    const OpenedProject got = open("copy");
    EXPECT_NE(got.token, first.token);
    EXPECT_EQ(got.moved_from, "");
    EXPECT_EQ(got.user.state, UserState::Elsewhere);
    EXPECT_FALSE(got.user.last_good.has_value());
    EXPECT_EQ(listed(), (Names{at("copy"), at("p")}));
    EXPECT_EQ(open("p").user.file.tabs, Names{"a.cpp"});
}

TEST_F(ProjectOpen, AStrangersTabsAreNeverUsed) {
    make_project("clone");
    UserFile theirs;
    theirs.token = std::string(32, 'b');
    theirs.tabs = {"key"};
    for (const char* name : {"user.vpf", ".user.vpf.bak"}) {
        make_file(std::string("clone/.vermilion/") + name,
                  vermilion::user_file_text(theirs).value());
    }
    const OpenedProject got = open("clone");
    EXPECT_NE(got.token, theirs.token);
    EXPECT_EQ(got.user.state, UserState::Elsewhere);
    EXPECT_TRUE(got.user.file.tabs.empty());
    EXPECT_FALSE(got.user.last_good.has_value());
}

// A repository that tracks user.vpf gets the person's own at a commit of everything: whoever reads
// it there cannot make another that passes for theirs.
TEST_F(ProjectOpen, APublishedFileLetsNobodyMakeAnother) {
    make_project("p");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    std::string published = text_of("p/.vermilion/user.vpf");
    EXPECT_EQ(published.find(first.token), std::string::npos);
    published.replace(published.find("a.cpp"), 5, "b.cpp");
    make_file("p/.vermilion/user.vpf", published);
    const OpenedProject got = open("p");
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(got.user.state, UserState::Elsewhere);
    EXPECT_EQ(got.user.last_good->tabs, Names{"a.cpp"});
}

TEST_F(ProjectOpen, AProjectClonedAgainKeepsItsNumberAndStartsFresh) {
    make_project("p");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    std::filesystem::remove_all(at("p"));
    make_project("p");
    const OpenedProject got = open("p");
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(got.user.state, UserState::Fresh);
}

TEST_F(ProjectOpen, TheSameProjectThroughALinkIsOneProject) {
    make_project("p");
    make_link("way", at("p"));
    const OpenedProject first = open("p");
    const OpenedProject got = open("way");
    EXPECT_EQ(got.path, at("p"));
    EXPECT_EQ(got.token, first.token);
    EXPECT_EQ(listed(), Names{at("p")});
}

TEST_F(ProjectOpen, WithoutRandomBytesNothingIsKept) {
    make_project("p");
    const Result<OpenedProject> got = vermilion::open_project(at("p"), list_, {no_bytes, no_bytes});
    ASSERT_TRUE(got.is_ok());
    EXPECT_FALSE(got.value().keeps);
    EXPECT_EQ(got.value().token, "");
    EXPECT_EQ(got.value().user.state, UserState::Fresh);
    EXPECT_TRUE(list_.entries().empty());
}

TEST_F(ProjectOpen, AReadOnlyProjectOpensAndKeepsNothing) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root writes everywhere";
    }
    make_project("p");
    close("p", open("p"), "a.cpp");
    ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0500), 0);
    const OpenedProject got = open("p");
    ASSERT_EQ(::chmod(at("p/.vermilion").c_str(), 0700), 0);
    EXPECT_FALSE(got.keeps);
    EXPECT_EQ(got.user.file.tabs, Names{"a.cpp"});
    EXPECT_EQ(listed(), Names{at("p")});
}

// The list's encrypted projects (M3.2b) are never taken for a regular one: not by the number its
// user.vpf is sealed with, not by its path.
TEST_F(ProjectOpen, AnEncryptedEntryIsNeverTakenForThisProject) {
    make_project("p");
    make_project("c.madder");
    const OpenedProject first = open("p");
    close("p", first, "a.cpp");
    const std::string uuid = "0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162";
    list_ = ProjectList();
    ASSERT_TRUE(list_.put_first(
        {at("gone.madder"), "", first.token, uuid, "2026-12-16", std::string(64, 'd')}));
    const OpenedProject got = open("p");
    EXPECT_NE(got.token, first.token);
    EXPECT_EQ(got.moved_from, "");
    EXPECT_EQ(listed(), (Names{at("p"), at("gone.madder")}));
    list_ = ProjectList();
    ASSERT_TRUE(list_.put_first(
        {at("c.madder"), "", first.token, uuid, "2026-12-16", std::string(64, 'd')}));
    EXPECT_NE(open("c.madder").token, first.token);
}

} // namespace
