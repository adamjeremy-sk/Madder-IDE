// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the list of known projects: its order, its limits, and state.ini's lines, damaged ones
// included.

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "core/settings_file.h"
#include "project/project_list.h"
#include "project_test_util.h"

namespace {

using madder::KnownProject;
using madder::ProjectList;
using vermilion::SettingsFile;

// A token of 32 digits that ends in `n`.
std::string token(int n) {
    std::string digits = std::to_string(n);
    return std::string(32 - digits.size(), '0') + digits;
}

KnownProject project(int n) {
    return {"/p/" + std::to_string(n), "Project " + std::to_string(n), token(n)};
}

// A container UUID whose eight digits end in `n` (0 to 9), and an encrypted project with it.
std::string uuid(int n) {
    return "0f3a7c1" + std::to_string(n) + "-5b2d-4e8f-9a6c-1d2e3f405162";
}

// A volume key's digest as the list keeps it (LuksHeader::key_digest), ending in `n`.
std::string digest(int n) {
    return std::string(63, 'd') + std::to_string(n);
}

KnownProject encrypted(int n) {
    return {
        "/c/" + uuid(n).substr(0, 8) + ".madder", "", token(n), uuid(n), "2026-12-16", digest(n)};
}

// The paths of the list, in its order.
std::vector<std::string> paths(const ProjectList& list) {
    std::vector<std::string> found;
    for (const KnownProject& entry : list.entries()) {
        found.push_back(entry.path);
    }
    return found;
}

TEST(ProjectListTest, TheNewestComesFirst) {
    ProjectList list;
    for (int n : {1, 2, 3, 1}) {
        EXPECT_TRUE(list.put_first(project(n)));
    }
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/3", "/p/2"}));
    EXPECT_TRUE(list.remove("/p/3"));
    EXPECT_FALSE(list.remove("/p/3"));
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/2"}));
}

TEST(ProjectListTest, AnEntryTakesThePlaceOfItsPathAndItsToken) {
    ProjectList list;
    for (int n : {1, 2, 3}) {
        list.put_first(project(n));
    }
    EXPECT_TRUE(list.put_first({"/p/1", "Moved", token(2)}));
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/3"}));
    EXPECT_EQ(list.with_path("/p/1")->name, "Moved");
    EXPECT_EQ(list.with_path("/p/1")->token, token(2));
    EXPECT_EQ(list.with_path("/p/2"), nullptr);
    EXPECT_EQ(list.with_path("/p/3")->token, token(3));
}

TEST(ProjectListTest, AnEntryOfTheListCanBePutFirst) {
    ProjectList list;
    for (int n : {1, 2, 3}) {
        list.put_first(project(n));
    }
    EXPECT_TRUE(list.put_first(*list.with_path("/p/1")));
    EXPECT_EQ(list.entries()[0], project(1));
    EXPECT_EQ(list.entries().size(), 3u);
}

TEST(ProjectListTest, WhatStateIniCannotGiveBackIsRefused) {
    ProjectList list;
    list.put_first(project(1));
    EXPECT_FALSE(list.put_first({"p/2", "Two", token(2)}));
    EXPECT_FALSE(list.put_first({"/p/1", "a\nb", token(2)}));
    EXPECT_FALSE(list.put_first({"/p/1", "", token(2)}));
    EXPECT_FALSE(list.put_first({"/p/1", "Two", "2"}));
    ASSERT_EQ(list.entries().size(), 1u);
    EXPECT_EQ(list.entries()[0], project(1));
}

TEST(ProjectListTest, TheOldestIsDroppedPastTheLimit) {
    ProjectList list;
    for (int n = 0; n < 201; ++n) {
        list.put_first(project(n));
    }
    EXPECT_EQ(list.entries().size(), 200u);
    EXPECT_EQ(list.entries().front(), project(200));
    EXPECT_EQ(list.entries().back(), project(1));
}

TEST(ProjectListTest, AnEncryptedEntryIsKnownByItsUuidAndItsKeyDigest) {
    ProjectList list;
    list.put_first(project(1));
    ASSERT_TRUE(list.put_first(encrypted(2)));
    ASSERT_TRUE(list.put_first(encrypted(3)));
    EXPECT_EQ(*list.with_uuid(uuid(2)), encrypted(2));
    EXPECT_EQ(*list.with_path("/c/0f3a7c13.madder"), encrypted(3));
    EXPECT_EQ(list.with_uuid(""), nullptr);
    EXPECT_TRUE(madder::is_known_container(list, uuid(2), digest(2)));
    EXPECT_FALSE(madder::is_known_container(list, uuid(4), digest(4)));
    // A copy of the UUID without the volume key: another digest.
    EXPECT_FALSE(madder::is_known_container(list, uuid(2), digest(3)));
    EXPECT_FALSE(madder::is_known_container(list, uuid(2), ""));
    // An entry with its UUID takes its place, whatever else differs: the file renamed, then opened.
    KnownProject renamed = encrypted(2);
    renamed.path = "/c/copy.madder";
    renamed.token = token(7);
    renamed.last_opened = madder::list_date_today();
    ASSERT_TRUE(list.put_first(renamed));
    EXPECT_EQ(paths(list),
              (std::vector<std::string>{"/c/copy.madder", "/c/0f3a7c13.madder", "/p/1"}));
    // Another's path and a regular project's token are taken over too.
    KnownProject other = encrypted(5);
    other.path = "/c/0f3a7c13.madder";
    other.token = token(1);
    ASSERT_TRUE(list.put_first(other));
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/c/0f3a7c13.madder", "/c/copy.madder"}));
}

TEST(ProjectListTest, AnEncryptedEntryStateIniCannotGiveBackIsRefused) {
    const std::pair<std::string KnownProject::*, const char*> refused[] = {
        {&KnownProject::name, "Secret"},
        {&KnownProject::path, "/c/0f3a7c12.img"},
        {&KnownProject::path, "c/0f3a7c12.madder"},
        {&KnownProject::token, "pvp"},
        {&KnownProject::uuid, "0F3A7C12-5B2D-4E8F-9A6C-1D2E3F405162"},
        {&KnownProject::uuid, "0f3a7c12"},
        {&KnownProject::last_opened, ""},
        {&KnownProject::last_opened, "2026-02-29"},
        {&KnownProject::last_opened, "2026-13-01"},
        {&KnownProject::last_opened, "2026-00-10"},
        {&KnownProject::last_opened, "2026-12-00"},
        {&KnownProject::last_opened, "0000-12-16"},
        {&KnownProject::last_opened, "20x6-12-16"},
        {&KnownProject::last_opened, "2026/12/16"},
        {&KnownProject::last_opened, "2026-12-16 "},
        {&KnownProject::key_digest, ""},
        {&KnownProject::key_digest, "D"},
        {&KnownProject::key_digest, "ddd"},
        {&KnownProject::key_digest,
         "DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD"},
        {&KnownProject::key_digest,
         "gggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggg"},
        {&KnownProject::key_digest,
         "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd0"},
    };
    ProjectList list;
    list.put_first(encrypted(1));
    for (const auto& [field, value] : refused) {
        KnownProject entry = encrypted(2);
        entry.*field = value;
        EXPECT_FALSE(list.put_first(entry)) << value;
    }
    KnownProject dated = project(3); // a regular project has no date and no digest
    dated.last_opened = "2026-12-16";
    EXPECT_FALSE(list.put_first(dated));
    KnownProject digested = project(3);
    digested.key_digest = digest(3);
    EXPECT_FALSE(list.put_first(digested));
    EXPECT_EQ(list.entries(), std::vector<KnownProject>{encrypted(1)});
    KnownProject leap = encrypted(2);
    leap.last_opened = "2024-02-29";
    EXPECT_TRUE(list.put_first(leap));
}

class ProjectListFile : public project_test::FolderTest {
protected:
    // The list once it has been saved and loaded.
    ProjectList saved(const ProjectList& list) const {
        vermilion::SettingsFile file(at("state.ini"));
        file.load();
        madder::store_projects(list, file, "ide");
        EXPECT_TRUE(file.save().is_ok());
        vermilion::SettingsFile again(at("state.ini"));
        EXPECT_EQ(again.load(), vermilion::SettingsLoad::Loaded);
        return madder::load_projects(again, "ide");
    }
};

TEST_F(ProjectListFile, EveryPathAndNameComesBack) {
    ProjectList list;
    list.put_first({"/p/a b\\c%20", "back\\slash  two", token(1)});
    list.put_first({"/p/\xff\xfe", "caf\xc3\xa9 = #1; [x]", token(2)});
    list.put_first({"/", "Root", token(3)});
    list.put_first({"/p/line\nfeed", "L", token(4)});
    EXPECT_EQ(saved(list).entries(), list.entries());
    EXPECT_TRUE(saved(ProjectList()).entries().empty());
}

TEST_F(ProjectListFile, TheLongestPathsStayWithinTheirShare) {
    ProjectList list;
    for (int n = 0; n < 60; ++n) {
        std::string path = "/" + std::to_string(n);
        while (path.size() < 4000) {
            path += "/\xe6\x97\xa5\xe6\x9c\xac";
        }
        EXPECT_TRUE(list.put_first({path, std::string(100, '\\'), token(n)}));
    }
    EXPECT_GE(list.entries().size(), 10u);
    EXPECT_LT(list.entries().size(), 13u);
    EXPECT_EQ(list.entries().front().token, token(59));
    EXPECT_EQ(saved(list).entries(), list.entries());
    EXPECT_LE(text_of("state.ini").size(), madder::kProjectListBytes + 64);
}

// A backslash takes two bytes in state.ini, so names of them count double.
TEST_F(ProjectListFile, NamesOfBackslashesStayWithinTheirShare) {
    ProjectList list;
    for (int n = 0; n < 200; ++n) {
        const std::string path = "/" + std::to_string(1000 + n) + std::string(485, 'x');
        EXPECT_TRUE(list.put_first({path, std::string(100, '\\'), token(n)}));
    }
    EXPECT_GT(list.entries().size(), 170u);
    EXPECT_EQ(saved(list).entries(), list.entries());
    EXPECT_LE(text_of("state.ini").size(), madder::kProjectListBytes + 64);
}

TEST_F(ProjectListFile, ALineOfAnotherFormIsDropped) {
    vermilion::SettingsFile file(at("state.ini"));
    file.set_string("ide", "projects",
                    token(1) + " file:///p/1 One\n\nnonsense\n" + token(2) + " file:///p/2\n" +
                        token(2) + " file://host/p/2 Two\n" + token(2) + " /p/2 Two\n" +
                        "2 file:///p/2 Two\n" + token(2) + " file:///p/2  Two\n" + token(1) +
                        " file:///p/9 Same token\n" + token(8) + " file:///p/1 Same path\n" +
                        token(3) + " file:///p/3 Number Three");
    const ProjectList list = madder::load_projects(file, "ide");
    EXPECT_EQ(paths(list), (std::vector<std::string>{"/p/1", "/p/3"}));
    EXPECT_EQ(list.entries()[0].name, "One");
    EXPECT_EQ(list.entries()[1].name, "Number Three");
    EXPECT_TRUE(madder::load_projects(file, "light").entries().empty());
}

TEST_F(ProjectListFile, AnEncryptedEntryIsALineWithoutItsName) {
    ProjectList list;
    list.put_first(project(1));
    list.put_first({"/c/a b\\c%20\n.madder", "", token(2), uuid(2), "2024-02-29", digest(2)});
    list.put_first(encrypted(3));
    EXPECT_EQ(saved(list).entries(), list.entries());
    vermilion::SettingsFile file(at("state.ini"));
    file.load();
    EXPECT_EQ(file.get_string("ide", "projects", ""),
              "pvp " + token(3) + " file:///c/0f3a7c13.madder " + uuid(3) + " " + digest(3) +
                  " 2026-12-16\npvp " + token(2) + " file:///c/a%20b%5Cc%2520%0A.madder " +
                  uuid(2) + " " + digest(2) + " 2024-02-29\n" + token(1) +
                  " file:///p/1 Project 1");
}

// Lines someone could write into state.ini (pass 3, J1), each with the token, UUID or path of an
// honest entry, before the honest lines and after them.
TEST_F(ProjectListFile, AnEncryptedLineOfAnotherFormIsDroppedWherever) {
    ProjectList honest;
    honest.put_first(encrypted(2));
    honest.put_first(project(1));
    vermilion::SettingsFile file(at("state.ini"));
    madder::store_projects(honest, file, "ide");
    const std::string lines = file.get_string("ide", "projects", "");
    const std::string t = " " + token(1);
    const std::string d = " " + digest(2) + " ";
    const std::string u = " " + uuid(2) + d;
    const std::string at_x = t + " file:///c/x.madder" + u;
    const std::string hostile[] = {
        "pvp pvp file:///c/x.madder" + u + "2026-12-16",
        "pvp 0123 file:///c/x.madder" + u + "2026-12-16",
        "pvp" + t + " file:///c/x.madder 0F3A7C12-5B2D-4E8F-9A6C-1D2E3F405162" + d + "2026-12-16",
        "pvp" + t + " file:///c/x.madder ../../etc/passwd" + d + "2026-12-16",
        "pvp" + t + " file:///c/x.madder " + uuid(2) + " 2026-12-16", // the form before fix A9
        "pvp" + t + " file:///c/x.madder " + uuid(2) + " " + std::string(64, 'D') + " 2026-12-16",
        "pvp" + t + " file:///c/x.madder " + uuid(2) + " " + digest(2) + "0 2026-12-16",
        "pvp" + t + " http://example.invalid/x.madder" + u + "2026-12-16",
        "pvp" + t + " file://host/c/x.madder" + u + "2026-12-16",
        "pvp" + t + " file:x.madder" + u + "2026-12-16",
        "pvp" + t + " file:///c/a%00b.madder" + u + "2026-12-16",
        "pvp" + t + " file:///dev/zero" + u + "2026-12-16",
        "pvp" + at_x + "2026-13-45",
        "pvp" + at_x + "99999-01-01",
        "pvp" + at_x,
        "pvp" + at_x + "2026-12-16 extra",
        "pvp" + at_x + "2026-12-16 Secret Name",
        "pvp" + at_x + "2026-12-16\r",
        "pvp " + at_x + "2026-12-16",
        "pvp" + t + " file:///c/x.madder " + d + "2026-12-16",
        "pvp\t" + token(1) + "\tfile:///c/x.madder\t" + uuid(2) + "\t" + digest(2) + "\t2026-12-16",
        "pvp" + t + " file:///p/2 Project",
        "pvp",
        "pvp ",
        "",
    };
    for (const std::string& line : hostile) {
        file.set_string("ide", "projects", line + "\n" + lines);
        EXPECT_EQ(madder::load_projects(file, "ide").entries(), honest.entries()) << line;
        file.set_string("ide", "projects", lines + "\n" + line);
        EXPECT_EQ(madder::load_projects(file, "ide").entries(), honest.entries()) << line;
    }
    // After them, lines with their token, UUID or path are dropped; a renamed file and a regular
    // project named "pvp" are kept.
    file.set_string("ide", "projects",
                    lines + "\npvp" + at_x + "2026-12-16\npvp " + token(8) + " file:///c/y.madder" +
                        u + "2026-12-16\npvp " + token(5) + " file:///c/0f3a7c12.madder " +
                        uuid(5) + d + "2026-12-16\npvp " + token(6) +
                        " file:///c/deadbeef.madder " + uuid(6) + d + "2026-12-16\n" + token(7) +
                        " file:///p/7 pvp");
    const ProjectList kept = madder::load_projects(file, "ide");
    ASSERT_EQ(paths(kept), (std::vector<std::string>{"/p/1", "/c/0f3a7c12.madder",
                                                     "/c/deadbeef.madder", "/p/7"}));
    EXPECT_EQ(kept.entries()[2].uuid, uuid(6));
    EXPECT_EQ(kept.entries()[3].name, "pvp");
}

} // namespace
