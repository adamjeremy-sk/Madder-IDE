// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the IDE's recovery folder inside an encrypted project: made under the mount point, left
// out of git, and never reached through a link, whichever folder on the way is one (pass 3, E4).

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "core/recovery_folder.h"
#include "core/result.h"
#include "project/encrypted_recovery.h"
#include "project/project_open.h"
#include "project_test_util.h"

namespace {

using vermilion::RecoveryFolder;
using vermilion::Result;
using Names = std::vector<std::string>;

// "mount" stands for a container's mount point, holding a project; "outside" for the person's
// home, which holds the folders a link may lead to.
class EncryptedRecovery : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        make_folder("mount");
        ASSERT_TRUE(vermilion::create_project(at("mount"), "Secret").is_ok());
        make_folder("outside/.vermilion/recovery");
    }

    // Every name under the folder `name`, as paths from it, sorted; links are not followed.
    Names everything_in(const std::string& name) const {
        Names found;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(at(name))) {
            found.push_back(std::filesystem::relative(entry.path(), at(name)).string());
        }
        std::sort(found.begin(), found.end());
        return found;
    }

    Result<RecoveryFolder> recovery() const {
        return vermilion::encrypted_recovery_folder(at("mount"));
    }
};

TEST_F(EncryptedRecovery, IsMadeUnderTheMountPointAndLeftOutOfGit) {
    Result<RecoveryFolder> folder = recovery();
    ASSERT_TRUE(folder.is_ok()) << folder.error().message;
    ASSERT_TRUE(folder.value().write("a.vrec", ".vrec-tmp-", "head ", "text").is_ok());
    EXPECT_EQ(text_of("mount/.vermilion/recovery/ide/a.vrec"), "head text");
    EXPECT_EQ(mode_of("mount/.vermilion/recovery"), 0700u);
    EXPECT_EQ(mode_of("mount/.vermilion/recovery/ide"), 0700u);
    // git leaves out everything in .vermilion but the files it names again.
    EXPECT_EQ(text_of("mount/.vermilion/.gitignore"),
              "/*\n!/.gitignore\n!/project.vpf\n!/dictionary.txt\n");
    // Once made, it is opened as it is.
    ASSERT_TRUE(recovery().is_ok());
    EXPECT_EQ(names_in("mount/.vermilion/recovery/ide"), Names{"a.vrec"});
}

// A folder on the way and what a link in its place leads to: a folder outside where the next ones
// could be made, given from the test's folder or, starting with "../", from the link's.
struct LinkOnTheWay {
    const char* label;
    const char* folder;
    const char* target;
};

class EncryptedRecoveryLink : public EncryptedRecovery,
                              public ::testing::WithParamInterface<LinkOnTheWay> {};

TEST_P(EncryptedRecoveryLink, IsRefusedAndNothingIsMadeWhereItLeads) {
    const LinkOnTheWay& link = GetParam();
    make_folder("mount/.vermilion/recovery");
    std::filesystem::remove_all(at(link.folder));
    const std::string target = link.target;
    make_link(link.folder, target.rfind("../", 0) == 0 ? target : at(target));
    const Names before = everything_in("outside");
    const Result<RecoveryFolder> folder = recovery();
    ASSERT_FALSE(folder.is_ok());
    EXPECT_EQ(folder.error().message, "Could not open " + at("mount/.vermilion/recovery/ide") +
                                          ": " + vermilion::kRecoveryLinkMessage);
    EXPECT_EQ(everything_in("outside"), before);
    EXPECT_TRUE(is_link(link.folder));
}

const LinkOnTheWay kLinks[] = {
    {"TheMountPoint", "mount", "outside"},
    {"TheProjectsFolder", "mount/.vermilion", "outside/.vermilion"},
    {"TheProjectsFolderRelative", "mount/.vermilion", "../outside/.vermilion"},
    {"TheRecoveryFolder", "mount/.vermilion/recovery", "outside/.vermilion/recovery"},
    {"TheProgramsFolder", "mount/.vermilion/recovery/ide", "outside/.vermilion/recovery"},
    {"TheProgramsFolderToNothing", "mount/.vermilion/recovery/ide", "outside/gone"},
};

INSTANTIATE_TEST_SUITE_P(Each, EncryptedRecoveryLink, ::testing::ValuesIn(kLinks),
                         [](const auto& info) { return std::string(info.param.label); });

} // namespace
